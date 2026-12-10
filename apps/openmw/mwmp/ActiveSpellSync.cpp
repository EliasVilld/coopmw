#include "ActiveSpellSync.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <components/esm3/loadmgef.hpp>
#include <components/esm3/loadspel.hpp>
#include <components/esm/attr.hpp>
#include <components/openmw-mp/Base/BaseStructs.hpp>
#include <components/openmw-mp/Packets/ActiveEffectWire.hpp>
#include <components/openmw-mp/TimedLog.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/creaturestats.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/inventorystore.hpp"

#include "CellController.hpp"
#include "ClientExtension.hpp"
#include "LocalActor.hpp"
#include "LocalPlayer.hpp"
#include "Main.hpp"
#include "ActorSync.hpp"
#include "CombatSync.hpp"
#include "NetId.hpp"
#include "PlayerRegistry.hpp"

namespace
{
    using mwmp::ActiveSpellSync::Params;

    // Timestamps sent with the additions of this client's instances, by active spell id
    std::map<ESM::RefId, MWWorld::TimeStamp> sSentStamps;
    bool sRemovalMuted = false;
    unsigned int sCopyCounter = 0;
    // Constant effects of the local player's equipped items, restored by the server and not active again yet
    std::vector<mwmp::ActiveSpell> sRestoredEquipment;
    // Constant effects of the local player's equipped items not applied yet (no magnitude rolled), by active spell id:
    // sent at the next update, once applied
    std::vector<std::pair<ESM::RefId, int>> sUnsentEquipment;

    bool isApplied(const Params& spell)
    {
        return std::all_of(spell.getEffects().begin(), spell.getEffects().end(),
            [](const ESM::ActiveEffect& effect) { return (effect.mFlags & ESM::ActiveEffect::Flag_Applied) != 0; });
    }

    void sendEquipment(const Params& spell, int slot)
    {
        mwmp::Main::get().getLocalPlayer()->sendSpellsActiveAddition(
            mwmp::netId(spell.getSourceSpellId()), true, spell, slot);
    }

    // Start of the active spell id of a copy received from the network. Six decimals: the hour read back from it is
    // the sender's to about 1e-6, well within the comparison tolerance (sameStamp, and the server's)
    std::string receivedIdPrefix(const std::string& spellId, int day, double hour)
    {
        char key[64];
        std::snprintf(key, sizeof(key), "@%d:%.6f", day, hour);
        return "net:" + spellId + key + "#";
    }

    bool isReceivedCopy(const ESM::RefId& activeSpellId)
    {
        return activeSpellId.is<ESM::StringRefId>() && activeSpellId.getRefIdString().rfind("net:", 0) == 0;
    }

    bool sameStamp(const MWWorld::TimeStamp& stamp, int day, double hour)
    {
        return stamp.getDay() == day && std::abs(stamp.getHour() - hour) < 0.00005;
    }

    // The client that sends an actor's active spells: the local player's, or a local actor's
    enum class Owner
    {
        None,
        Player,
        Actor
    };

    Owner ownerOf(const MWWorld::Ptr& actor)
    {
        if (actor == MWMechanics::getPlayer())
            return Owner::Player;
        if (mwmp::Main::get().getCellController()->isLocalActor(actor))
            return Owner::Actor;
        return Owner::None;
    }

    // The record of a spell that lasts as long as its owner has it (ability, disease, blight, curse), otherwise nullptr
    const ESM::Spell* searchPermanentSpell(const ESM::RefId& id)
    {
        const ESM::Spell* spell = MWBase::Environment::get().getESMStore()->get<ESM::Spell>().search(id);
        if (spell == nullptr || spell->mData.mType == ESM::Spell::ST_Spell || spell->mData.mType == ESM::Spell::ST_Power)
            return nullptr;
        return spell;
    }

    // Timestamp already known for this instance: the one sent with its addition (taken out of the table if take),
    // or, for an instance received from the server (restored at the connection, or received before this client took
    // over the actor), the one its id carries, chosen at its addition and kept by the server
    bool knownStamp(const ESM::RefId& activeSpellId, bool take, MWWorld::TimeStamp& stamp)
    {
        auto it = sSentStamps.find(activeSpellId);
        if (it != sSentStamps.end())
        {
            stamp = it->second;
            if (take)
                sSentStamps.erase(it);
            return true;
        }
        // Generated id: neither sent from here nor a network copy (getRefIdString refuses it)
        if (!isReceivedCopy(activeSpellId))
            return false;
        const std::string& key = activeSpellId.getRefIdString();
        const std::size_t at = key.rfind('@');
        int day = 0;
        double hour = 0;
        if (at == std::string::npos || std::sscanf(key.c_str() + at, "@%d:%lf", &day, &hour) != 2)
            return false;
        stamp = MWWorld::TimeStamp(static_cast<float>(hour), day);
        return true;
    }
}

namespace mwmp::ActiveSpellSync
{
    QueueSnapshot prepareQueue(const MWWorld::Ptr& actor, std::vector<Params>& queue, const Collection& spells)
    {
        QueueSnapshot snapshot;
        if (!sUnsentEquipment.empty() && actor == MWMechanics::getPlayer())
        {
            for (const auto& [activeSpellId, slot] : sUnsentEquipment)
            {
                auto found = std::find_if(spells.begin(), spells.end(),
                    [&](const Params& spell) { return spell.getActiveSpellId() == activeSpellId; });
                if (found != spells.end())
                    sendEquipment(*found, slot);
            }
            sUnsentEquipment.clear();
        }
        if (queue.empty())
            return snapshot;
        const Owner owner = ownerOf(actor);
        if (owner == Owner::None)
            return snapshot;
        if (owner == Owner::Player)
        {
            for (auto it = queue.begin(); it != queue.end();)
            {
                if (!isReceivedCopy(it->getActiveSpellId()) && !CombatSync::removePvpBlockedEffects(actor, *it))
                    it = queue.erase(it);
                else
                    ++it;
            }
        }
        snapshot.mActive = true;
        snapshot.mKnown.reserve(spells.size());
        for (const Params& spell : spells)
            snapshot.mKnown.push_back(spell.getActiveSpellId());
        return snapshot;
    }

    void sendAdded(const MWWorld::Ptr& actor, const QueueSnapshot& snapshot, const Collection& spells)
    {
        if (!snapshot.mActive)
            return;
        const Owner owner = ownerOf(actor);
        for (const Params& spell : spells)
        {
            const ESM::RefId activeSpellId = spell.getActiveSpellId();
            if (isReceivedCopy(activeSpellId)
                || std::find(snapshot.mKnown.begin(), snapshot.mKnown.end(), activeSpellId) != snapshot.mKnown.end())
                continue;
            const std::string id = netId(spell.getSourceSpellId());
            const bool stacking = spell.hasFlag(ESM::ActiveSpells::Flag_Stackable);
            if (owner == Owner::Player)
                Main::get().getLocalPlayer()->sendSpellsActiveAddition(id, stacking, spell);
            else if (LocalActor* localActor = Main::get().getCellController()->getLocalActor(actor))
                localActor->sendSpellsActiveAddition(id, stacking, spell);
        }
    }

    void onAbilityAdded(const MWWorld::Ptr& actor, const Params& spell)
    {
        // Player only: the copy of an actor has the same spells in its own record
        if (ownerOf(actor) == Owner::Player)
            Main::get().getLocalPlayer()->sendSpellsActiveAddition(netId(spell.getSourceSpellId()), false, spell);
    }

    Params equipmentParams(const MWWorld::Ptr& actor, int slot, Params params)
    {
        if (sRestoredEquipment.empty() || actor != MWMechanics::getPlayer())
            return params;
        auto restored = std::find_if(sRestoredEquipment.begin(), sRestoredEquipment.end(),
            [&](const ActiveSpell& spell) { return spell.equipmentSlot == slot; });
        if (restored == sRestoredEquipment.end())
            return params;
        // Another item in this slot now: its own roll
        if (restored->id == netId(params.getSourceSpellId()))
        {
            for (ESM::ActiveEffect& effect : params.getEffects())
            {
                auto received = std::find_if(restored->params.mEffects.begin(), restored->params.mEffects.end(),
                    [&](const ESM::ActiveEffect& candidate) {
                        return candidate.mEffectId == effect.mEffectId && candidate.mArg == effect.mArg;
                    });
                if (received == restored->params.mEffects.end())
                    continue;
                // The magnitude rolled at the time, resistances included: not rolled nor scaled again
                effect.mMinMagnitude = received->mMagnitude;
                effect.mMaxMagnitude = received->mMagnitude;
                effect.mFlags |= ESM::ActiveEffect::Flag_Ignore_Resistances | ESM::ActiveEffect::Flag_Ignore_Reflect
                    | ESM::ActiveEffect::Flag_Ignore_SpellAbsorption;
                // Used once: the next effect of the same kind has its own magnitude
                restored->params.mEffects.erase(received);
            }
            LOG_APPEND(ClientExtension::traceLevel(), "- Restored the magnitudes of %s in equipment slot %d",
                restored->id.c_str(), slot);
        }
        sRestoredEquipment.erase(restored);
        return params;
    }

    void onEquipmentAdded(const MWWorld::Ptr& actor, const Params& spell, int slot)
    {
        if (ownerOf(actor) != Owner::Player)
            return;
        // Not applied yet when the game is paused: the magnitude sent must be the one rolled
        if (isApplied(spell))
            sendEquipment(spell, slot);
        else
            sUnsentEquipment.emplace_back(spell.getActiveSpellId(), slot);
    }

    void onEquipmentRemoved(const MWWorld::Ptr& actor, const Params& spell)
    {
        if (ownerOf(actor) != Owner::Player)
            return;
        // Never sent: nothing to remove on the server
        if (std::erase_if(
                sUnsentEquipment, [&](const auto& unsent) { return unsent.first == spell.getActiveSpellId(); })
            > 0)
            return;
        onSpellRemoved(actor, spell);
    }

    int equipmentSlotOf(const MWWorld::Ptr& actor, const Params& spell)
    {
        if (!spell.hasFlag(ESM::ActiveSpells::Flag_Equipment) || !actor.getClass().hasInventoryStore(actor))
            return -1;
        const MWWorld::InventoryStore& store = actor.getClass().getInventoryStore(actor);
        for (int slot = 0; slot < MWWorld::InventoryStore::Slots; ++slot)
        {
            const auto item = store.getSlot(slot);
            if (item != store.end() && item->getCellRef().getRefNum().isSet()
                && item->getCellRef().getRefNum() == spell.getItem())
                return slot;
        }
        return -1;
    }

    void clearRestoredEquipment()
    {
        sRestoredEquipment.clear();
    }

    void onEffectRemoved(const MWWorld::Ptr& actor, const Params& spell)
    {
        if (spell.getEffects().empty())
            onSpellRemoved(actor, spell);
    }

    void onSpellRemoved(const MWWorld::Ptr& actor, const Params& spell)
    {
        if (sRemovalMuted)
            return;
        const Owner owner = ownerOf(actor);
        if (owner == Owner::None)
            return;
        const std::string id = netId(spell.getSourceSpellId());
        const bool stacking = isStackingSpell(id);
        // The timestamp sent with this instance's addition tells the others (and the server) which instance ended
        MWWorld::TimeStamp stamp;
        knownStamp(spell.getActiveSpellId(), true, stamp);
        if (owner == Owner::Player)
            Main::get().getLocalPlayer()->sendSpellsActiveRemoval(id, stacking, stamp);
        else if (LocalActor* localActor = Main::get().getCellController()->getLocalActor(actor))
            localActor->sendSpellsActiveRemoval(id, stacking, stamp);
    }

    RemovalMute::RemovalMute()
        : mPrevious(sRemovalMuted)
    {
        sRemovalMuted = true;
    }

    RemovalMute::~RemovalMute()
    {
        sRemovalMuted = mPrevious;
    }

    void addReceived(const MWWorld::Ptr& actor, const ActiveSpell& spell)
    {
        if (actor.isEmpty())
            return;
        if (spell.isEquipmentSpell)
        {
            if (actor == MWMechanics::getPlayer() && spell.equipmentSlot >= 0
                && spell.equipmentSlot < MWWorld::InventoryStore::Slots)
            {
                std::erase_if(sRestoredEquipment,
                    [&](const ActiveSpell& kept) { return kept.equipmentSlot == spell.equipmentSlot; });
                sRestoredEquipment.push_back(spell);
            }
            return;
        }
        const ESM::RefId spellId = ESM::RefId::stringRefId(spell.id);
        const ESM::Spell* permanent = searchPermanentSpell(spellId);
        if (permanent != nullptr && actor == MWMechanics::getPlayer())
        {
            // The local player's spellbook alone decides: it makes the effect active again by itself, and the others
            // are told of a recorded effect it no longer has
            if (!actor.getClass().getCreatureStats(actor).getSpells().hasSpell(permanent))
                Main::get().getLocalPlayer()->sendSpellsActiveRemoval(
                    spell.id, false, MWWorld::TimeStamp(static_cast<float>(spell.timestampHour), spell.timestampDay));
            return;
        }
        // The caster itself, not its actor id (actor ids are local and may collide)
        const MWWorld::Ptr caster = permanent != nullptr ? actor : ActorSync::getTargetActorPtr(spell.caster);
        // No check of the spell's existence: effects of potions, ingredients and items come this way too
        Params params(caster, spellId, spell.params.mDisplayName, ESM::RefNum());
        params.getEffects() = spell.params.mEffects;
        // An effect on a skill or an attribute that does not say which one would raise an error every frame
        const std::size_t unusable = std::erase_if(params.getEffects(), [](const ESM::ActiveEffect& effect) {
            const ESM::RefId* arg = std::get_if<ESM::RefId>(&effect.mArg);
            return arg != nullptr && isEffectArgMissing(effect.mEffectId, *arg);
        });
        if (unusable > 0)
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Ignored %d effect(s) of %s received without their skill or attribute",
                static_cast<int>(unusable), spell.id.c_str());
        if (params.getEffects().empty())
            return;
        params.setActiveSpellId(ESM::RefId::stringRefId(
            receivedIdPrefix(spell.id, spell.timestampDay, spell.timestampHour) + std::to_string(++sCopyCounter)));
        // Temporary: it ends with its duration or with the removal packet (Flag_SpellStore would drop it, since it
        // does not come from the spellbook). A permanent spell has no duration: only the removal packet ends it
        if (permanent == nullptr)
            params.setFlag(ESM::ActiveSpells::Flag_Temporary);
        else if (permanent->mData.mType == ESM::Spell::ST_Ability)
            params.setFlag(ESM::ActiveSpells::Flag_AffectsBaseValues);
        if (spell.isStackingSpell)
            params.setFlag(ESM::ActiveSpells::Flag_Stackable);
        actor.getClass().getCreatureStats(actor).getActiveSpells().addSpell(params);
    }

    void removeReceived(const MWWorld::Ptr& actor, const ActiveSpell& spell, bool localPlayer)
    {
        if (actor.isEmpty())
            return;
        MWMechanics::ActiveSpells& activeSpells = actor.getClass().getCreatureStats(actor).getActiveSpells();
        const ESM::RefId spellId = ESM::RefId::stringRefId(spell.id);
        const bool dated = spell.timestampDay != 0 || spell.timestampHour != 0;
        const ESM::Spell* permanent = searchPermanentSpell(spellId);
        // Cast again while active, a spell that does not stack has a newer instance, which the end of the former one
        // must leave alone (a permanent one is never replaced: whatever its date, it is the same)
        bool hasOther = false;
        if (!spell.isStackingSpell && dated && permanent == nullptr)
        {
            for (const Params& instance : activeSpells)
            {
                MWWorld::TimeStamp stamp;
                if (instance.getSourceSpellId() != spellId || !isReceivedCopy(instance.getActiveSpellId())
                    || !knownStamp(instance.getActiveSpellId(), false, stamp))
                    continue;
                if (sameStamp(stamp, spell.timestampDay, spell.timestampHour))
                {
                    activeSpells.removeEffectsByActiveSpellId(actor, instance.getActiveSpellId());
                    return;
                }
                hasOther = true;
            }
        }
        if (hasOther)
            return;
        if (!spell.isStackingSpell)
        {
            // The copy of a player has the abilities of its race and birthsign: it would make this one active again
            if (permanent != nullptr && PlayerRegistry::isDedicatedPlayer(actor))
                actor.getClass().getCreatureStats(actor).getSpells().remove(permanent, false);
            activeSpells.removeEffectsBySourceSpellId(actor, spellId);
            return;
        }
        // Stacking spell: the instance named by the sender's timestamp. Removed by purge, so that every effect is
        // undone and its VFX removed. If it already expired here (same duration on both sides), nothing is removed
        const std::string prefix = receivedIdPrefix(spell.id, spell.timestampDay, spell.timestampHour);
        for (const Params& instance : activeSpells)
        {
            const ESM::RefId activeSpellId = instance.getActiveSpellId();
            if (isReceivedCopy(activeSpellId) && activeSpellId.getRefIdString().rfind(prefix, 0) == 0)
            {
                activeSpells.removeEffectsByActiveSpellId(actor, activeSpellId);
                return;
            }
        }
        if (localPlayer)
        {
            // An instance added on this client: its timestamp was sent with its addition
            for (auto it = sSentStamps.begin(); it != sSentStamps.end(); ++it)
            {
                if (sameStamp(it->second, spell.timestampDay, spell.timestampHour))
                {
                    const ESM::RefId activeSpellId = it->first;
                    sSentStamps.erase(it);
                    activeSpells.removeEffectsByActiveSpellId(actor, activeSpellId);
                    return;
                }
            }
            LOG_APPEND(ClientExtension::traceLevel(), "-- spell with this ID and timestamp could not be found!");
        }
    }

    MWWorld::TimeStamp stampAddition(const ESM::RefId& activeSpellId)
    {
        MWWorld::TimeStamp stamp = MWBase::Environment::get().getWorld()->getTimeStamp();
        // Two instances added at the same game time (same frame) still need distinct identities
        bool taken = true;
        while (taken)
        {
            taken = false;
            for (const auto& [id, sent] : sSentStamps)
            {
                if (sameStamp(sent, stamp.getDay(), stamp.getHour()))
                {
                    stamp = MWWorld::TimeStamp(stamp.getHour() + 0.0001f, stamp.getDay());
                    taken = true;
                    break;
                }
            }
        }
        // Instances ended otherwise than by expiry (dispel, death...) are never taken back: keep the table bounded
        // (the smallest id is dropped, not the oldest one)
        if (sSentStamps.size() >= 512)
            sSentStamps.erase(sSentStamps.begin());
        sSentStamps[activeSpellId] = stamp;
        return stamp;
    }

    MWWorld::TimeStamp stampOf(const ESM::RefId& activeSpellId)
    {
        MWWorld::TimeStamp stamp;
        if (knownStamp(activeSpellId, false, stamp))
            return stamp;
        return stampAddition(activeSpellId);
    }

    bool linkSummonedCreature(MWMechanics::ActiveSpells& spells, const ESM::RefId& effectId, ESM::RefNum creature)
    {
        for (Params& spell : spells.getSpellsForSync())
        {
            for (ESM::ActiveEffect& effect : spell.getEffects())
            {
                if (effect.mEffectId != effectId)
                    continue;
                const ESM::RefNum* current = std::get_if<ESM::RefNum>(&effect.mArg);
                if (current == nullptr || !current->isSet())
                {
                    effect.mArg = creature;
                    return true;
                }
            }
        }
        return false;
    }

    void purgeEffectByArg(MWMechanics::ActiveSpells& spells, const ESM::RefId& effectId, int effectArg)
    {
        const ESM::RefId argRefId = ESM::Attribute::indexToRefId(effectArg);
        for (Params& spell : spells.getSpellsForSync())
        {
            auto& effects = spell.getEffects();
            effects.erase(std::remove_if(effects.begin(), effects.end(),
                              [&](const ESM::ActiveEffect& effect) {
                                  return effect.mEffectId == effectId && std::holds_alternative<ESM::RefId>(effect.mArg)
                                      && std::get<ESM::RefId>(effect.mArg) == argRefId;
                              }),
                effects.end());
        }
    }

    bool isStackingSpell(const std::string& id)
    {
        return !MWBase::Environment::get().getWorld()->getStore().get<ESM::Spell>().search(ESM::RefId::stringRefId(id));
    }

    void reset()
    {
        sSentStamps.clear();
        sRestoredEquipment.clear();
        sUnsentEquipment.clear();
    }
}
