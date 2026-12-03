#include <algorithm>
#include <chrono>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/Utils.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/lower.hpp>

#include <components/misc/rng.hpp>

#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <optional>
#include <set>

#include "../mwbase/environment.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/luamanager.hpp" // P6: hit handled by the victim's Lua combat scripts
#include "../mwbase/windowmanager.hpp" // P118
#include "../mwgui/inventorywindow.hpp" // P118
#include "../mwbase/world.hpp"

#include "../mwmechanics/creaturestats.hpp"
#include "../mwmechanics/npcstats.hpp"
#include "../mwmechanics/combat.hpp"
#include "../mwmechanics/levelledlist.hpp"
#include <components/esm3/loadlevlist.hpp>
#include <components/esm3/loadalch.hpp>
#include <components/esm3/loadappa.hpp>
#include <components/esm3/loadarmo.hpp>
#include <components/esm3/loadbook.hpp>
#include <components/esm3/loadclot.hpp>
#include <components/esm3/loadingr.hpp>
#include <components/esm3/loadmisc.hpp>
#include <components/esm3/loadrepa.hpp>
#include <components/esm3/loadweap.hpp>
#include <components/esm3/loadlock.hpp>
#include <components/esm3/loadprob.hpp>
#include "../mwmechanics/drawstate.hpp"
#include "../mwworld/player.hpp"
#include <components/vfs/pathutil.hpp>
#include <components/settings/settings.hpp>
#include <components/settings/values.hpp>
#include "../mwphysics/collisiontype.hpp"
#include "../mwphysics/physicssystem.hpp"
#include "../mwworld/worldmodel.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwmechanics/spellcasting.hpp"
#include "../mwmechanics/spellutil.hpp"
#include "../mwmechanics/actorutil.hpp"

#include "../mwrender/animation.hpp"

#include "../mwworld/class.hpp"
#include "../mwworld/inventorystore.hpp"
#include "../mwbase/soundmanager.hpp" // P77
#include <components/fallback/fallback.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/esm3/loadcrea.hpp>
#include <components/esm3/loadnpc.hpp>

#include "MechanicsHelper.hpp"
#include "Main.hpp"
#include "Networking.hpp"
#include "LocalPlayer.hpp"
#include "LocalActor.hpp"
#include "ActorList.hpp"
#include "DedicatedPlayer.hpp"
#include "PlayerList.hpp"
#include "ObjectList.hpp"
#include "CellController.hpp"
#include "LuaCoop.hpp"
#include "HitResult.hpp"
#include "DedicatedActor.hpp"

using namespace mwmp;

osg::Vec3f MechanicsHelper::getLinearInterpolation(osg::Vec3f start, osg::Vec3f end, float percent)
{
    osg::Vec3f position(percent, percent, percent);

    return (start + osg::componentMultiply(position, (end - start)));
}

ESM::Position MechanicsHelper::getPositionFromVector(osg::Vec3f vector)
{
    ESM::Position position;
    position.pos[0] = vector.x();
    position.pos[1] = vector.y();
    position.pos[2] = vector.z();

    return position;
}

// Inspired by similar code in mwclass\creaturelevlist.cpp
//
// TODO: Add handling of scaling based on leveled list's assigned scale
void MechanicsHelper::spawnLeveledCreatures(MWWorld::CellStore* cellStore)
{
    MWWorld::CellRefList<ESM::CreatureLevList> *creatureLevList = cellStore->getCreatureLists();
    mwmp::ObjectList *objectList = mwmp::Main::get().getNetworking()->getObjectList();
    objectList->reset();
    objectList->packetOrigin = mwmp::CLIENT_GAMEPLAY;

    int spawnCount = 0;

    for (auto &lref : creatureLevList->mList)
    {
        MWWorld::Ptr ptr(&lref, cellStore);

        auto* levListBase = static_cast<const ESM::LevelledListBase*>(ptr.get<ESM::CreatureLevList>()->mBase);
        ESM::RefId id = MWMechanics::getLevelledItem(levListBase, true, Misc::Rng::getGenerator());

        if (!id.empty())
        {
            const MWWorld::ESMStore& store = MWBase::Environment::get().getWorld()->getStore();
            MWWorld::ManualRef manualRef(store, id);
            manualRef.getPtr().getCellRef().setPosition(ptr.getCellRef().getPosition());
            MWWorld::Ptr placed = MWBase::Environment::get().getWorld()->placeObject(manualRef.getPtr(), ptr.getCell(),
                                                                                     ptr.getCellRef().getPosition());
            objectList->addObjectSpawn(placed);
            MWBase::Environment::get().getWorld()->deleteObject(placed);

            spawnCount++;
        }
    }

    if (spawnCount > 0)
        objectList->sendObjectSpawn();
}

bool MechanicsHelper::isUsingRangedWeapon(const MWWorld::Ptr& ptr)
{
    if (ptr.getClass().hasInventoryStore(ptr))
    {
        MWWorld::InventoryStore &inventoryStore = ptr.getClass().getInventoryStore(ptr);
        MWWorld::ContainerStoreIterator weaponSlot = inventoryStore.getSlot(
            MWWorld::InventoryStore::Slot_CarriedRight);

        if (weaponSlot != inventoryStore.end() && weaponSlot->getType() == ESM::Weapon::sRecordId)
        {
            const ESM::Weapon* weaponRecord = weaponSlot->get<ESM::Weapon>()->mBase;

            if (weaponRecord->mData.mType >= ESM::Weapon::MarksmanBow)
                return true;
        }
    }

    return false;
}

Attack *MechanicsHelper::getLocalAttack(const MWWorld::Ptr& ptr)
{
    if (ptr == MWMechanics::getPlayer())
        return &mwmp::Main::get().getLocalPlayer()->attack;
    else if (mwmp::Main::get().getCellController()->isLocalActor(ptr))
    {
        auto* a = mwmp::Main::get().getCellController()->getLocalActor(ptr);
        if (a) return &a->attack;
        else LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "getLocalAttack: getLocalActor nullptr for %s", ptr.getCellRef().getRefId().toDebugString().c_str());
    }
    return nullptr;
}

bool MechanicsHelper::isAIEnabled()
{
    return mwmp::Main::isConnected() || MWBase::Environment::get().getMechanicsManager()->isAIActive();
}

bool MechanicsHelper::isAIRunHere(const MWWorld::Ptr& ptr)
{
    if (!mwmp::Main::isConnected())
        return true;
    return mwmp::Main::get().getCellController()->isLocalActor(ptr);
}

bool MechanicsHelper::isAIToggleBlocked()
{
    if (!mwmp::Main::isConnected())
        return false;
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "AI toggling is not available in coop");
    return true;
}

void MechanicsHelper::sendStartCombat(const MWWorld::Ptr& actor, const MWWorld::Ptr& target)
{
    if (!mwmp::Main::isConnected() || actor.isEmpty() || target.isEmpty() || !actor.isInCell()
        || !mwmp::Main::get().getLocalPlayer()->isLoggedIn()
        || !mwmp::Main::get().getCellController()->isLocalActor(actor))
        return;
    mwmp::ActorList* actorList = mwmp::Main::get().getNetworking()->getActorList();
    actorList->reset();
    actorList->cell = actor.getCell()->getCell()->getEsm3();
    actorList->addAiActor(actor, target, mwmp::BaseActorList::COMBAT);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Sending ID_ACTOR_AI start combat of %s against %s",
        actor.getCellRef().getRefId().toDebugString().c_str(), target.getCellRef().getRefId().toDebugString().c_str());
    actorList->sendAiActors();
}

void MechanicsHelper::useQuickKeyItem(const MWWorld::Ptr& item, bool magic)
{
    // P118: the single player code of QuickKeysMenu::activateQuickKey (OpenMW 0.52); InventoryWindow::useItem tells
    // the server
    MWBase::WindowManager* windowManager = MWBase::Environment::get().getWindowManager();
    MWWorld::Player& worldPlayer = MWBase::Environment::get().getWorld()->getPlayer();
    const MWWorld::Ptr player = MWBase::Environment::get().getWorld()->getPlayerPtr();
    MWWorld::InventoryStore& store = player.getClass().getInventoryStore(player);
    if (!magic)
    {
        if (!store.isEquipped(item))
            windowManager->useItem(item);
        // change draw state only if the item is in player's right hand
        const MWWorld::ConstContainerStoreIterator rightHand
            = store.getSlot(MWWorld::InventoryStore::Slot_CarriedRight);
        if (rightHand != store.end() && item == *rightHand)
            worldPlayer.setDrawState(MWMechanics::DrawState::Weapon);
        return;
    }

    // equip, if it can be equipped and isn't yet equipped
    if (!item.getClass().getEquipmentSlots(item).first.empty() && !store.isEquipped(item))
    {
        windowManager->useItem(item);
        // make sure that item was successfully equipped
        if (!store.isEquipped(item))
            return;
    }
    MWWorld::ContainerStoreIterator it = store.begin();
    for (; it != store.end(); ++it)
        if (*it == item)
            break;
    if (it == store.end())
        return;
    store.setSelectedEnchantItem(it);
    // to reset WindowManager::mSelectedSpell immediately
    windowManager->setSelectedEnchantItem(*it);
    worldPlayer.setDrawState(MWMechanics::DrawState::Spell);
}

namespace
{
    // P118: uses already made here and told to the server, waiting for their echo (lower case refId, time sent)
    std::vector<std::pair<std::string, std::chrono::steady_clock::time_point>> sToldItemUses;
    constexpr std::chrono::seconds sToldItemUseTimeout{ 5 };
    // P118: set while an echo nobody asked for is applied, so that use is not told back to the server
    bool sApplyingServerItemUse = false;

    std::string itemUseKey(const MWWorld::Ptr& item)
    {
        return Misc::StringUtils::lowerCase(item.getCellRef().getRefId().getRefIdString());
    }
}

void MechanicsHelper::notifyItemUse(const MWWorld::Ptr& item)
{
    if (sApplyingServerItemUse || !mwmp::Main::isConnected())
        return;
    const auto now = std::chrono::steady_clock::now();
    // A refused use gets no echo: forgotten after the timeout (an echo later than that means a lost connection)
    std::erase_if(sToldItemUses, [&](const auto& told) { return now - told.second > sToldItemUseTimeout; });
    sToldItemUses.emplace_back(itemUseKey(item), now);
    mwmp::Main::get().getLocalPlayer()->sendItemUse(item);
}

bool MechanicsHelper::isEchoOfToldItemUse(const std::string& refId)
{
    const std::string key = Misc::StringUtils::lowerCase(refId);
    const auto now = std::chrono::steady_clock::now();
    const auto told = std::find_if(sToldItemUses.begin(), sToldItemUses.end(),
        [&](const auto& entry) { return entry.first == key && now - entry.second <= sToldItemUseTimeout; });
    if (told != sToldItemUses.end())
    {
        sToldItemUses.erase(told);
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Item use echo of a use already made here, ignored (P118)");
        return true;
    }
    return false;
}

void MechanicsHelper::onItemUseEcho(const MWWorld::Ptr& item, bool magic, char drawState)
{
    // Asked by a server script: applied as in 0.8.1 (P117 rules for a magic item)
    const MWWorld::Ptr player = MWBase::Environment::get().getWorld()->getPlayerPtr();
    MWWorld::InventoryStore& store = player.getClass().getInventoryStore(player);
    const bool useIt = !magic || (!item.getClass().getEquipmentSlots(item).first.empty() && !store.isEquipped(item));
    sApplyingServerItemUse = true;
    if (useIt)
        MWBase::Environment::get().getWindowManager()->getInventoryWindow()->useItem(item);
    sApplyingServerItemUse = false;
    if (magic)
    {
        MWWorld::ContainerStoreIterator it = store.begin();
        for (; it != store.end(); ++it)
            if (*it == item)
                break;
        store.setSelectedEnchantItem(it);
        if (it != store.end())
            MWBase::Environment::get().getWindowManager()->setSelectedEnchantItem(*it);
    }
    if (drawState != static_cast<char>(MWMechanics::DrawState::Nothing))
        player.getClass().getNpcStats(player).setDrawState(static_cast<MWMechanics::DrawState>(drawState));
}

Attack *MechanicsHelper::getDedicatedAttack(const MWWorld::Ptr& ptr)
{
    if (mwmp::PlayerList::isDedicatedPlayer(ptr))
        return &mwmp::PlayerList::getPlayer(ptr)->attack;
    else if (mwmp::Main::get().getCellController()->isDedicatedActor(ptr))
    {
        auto* a = mwmp::Main::get().getCellController()->getDedicatedActor(ptr);
        if (a) return &a->attack;
        else LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "getDedicatedAttack: getDedicatedActor nullptr for %s", ptr.getCellRef().getRefId().toDebugString().c_str());
    }
    return nullptr;
}

void MechanicsHelper::sendLocalAttackNow(const MWWorld::Ptr& actor, Attack& attack)
{
    mwmp::ActorList* actorList = mwmp::Main::get().getNetworking()->getActorList();
    actorList->reset();
    actorList->cell = actor.getCell()->getCell()->getEsm3();
    actorList->addAttackActor(actor, attack);
    actorList->sendAttackActors();
    attack.shouldSend = false;
}

void MechanicsHelper::notifyDedicatedWindUp(const MWWorld::Ptr& ptr, bool instant)
{
    if (!mwmp::Main::get().getCellController()->isDedicatedActor(ptr))
        return;

    if (DedicatedActor* actor = mwmp::Main::get().getCellController()->getDedicatedActor(ptr))
        actor->onAttackWindUp(instant);
}

std::string MechanicsHelper::chooseCreatureAttackGroup(const MWWorld::Ptr& ptr, std::string_view attackType,
    const std::string& randomGroup, const MWRender::Animation& animation)
{
    Attack* dedicatedAttack = getDedicatedAttack(ptr);
    std::string_view type = dedicatedAttack != nullptr ? std::string_view(dedicatedAttack->attackAnimation) : attackType;

    int index = 0;
    if (type == "chop")
        index = 1;
    else if (type == "slash")
        index = 2;
    else if (type == "thrust")
        index = 3;

    // randomGroup is "attackN" or "swimattackN": keep its prefix (swimming or not)
    std::string prefix = randomGroup;
    while (!prefix.empty() && std::isdigit(static_cast<unsigned char>(prefix.back())))
        prefix.pop_back();

    int count = 0;
    while (animation.hasAnimation(prefix + std::to_string(count + 1)))
        ++count;

    if (index == 0 || count == 0)
        return randomGroup;

    return prefix + std::to_string((index - 1) % count + 1);
}

void MechanicsHelper::recordLocalAttackType(const MWWorld::Ptr& ptr, const std::string& attackType)
{
    Attack* localAttack = getLocalAttack(ptr);
    if (localAttack != nullptr)
        localAttack->attackAnimation = attackType;
}

Cast *MechanicsHelper::getLocalCast(const MWWorld::Ptr& ptr)
{
    if (ptr == MWMechanics::getPlayer())
        return &mwmp::Main::get().getLocalPlayer()->cast;
    else if (mwmp::Main::get().getCellController()->isLocalActor(ptr))
    {
        auto* a = mwmp::Main::get().getCellController()->getLocalActor(ptr);
        if (a) return &a->cast;
        else LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "getLocalCast: getLocalActor nullptr for %s", ptr.getCellRef().getRefId().toDebugString().c_str());
    }
    return nullptr;
}

void MechanicsHelper::prepareScriptedCastRelease(const MWWorld::Ptr& caster, const MWWorld::Ptr& target)
{
    if (!caster.getClass().isActor())
        return;

    Cast* localCast = getLocalCast(caster);
    if (localCast == nullptr)
        return;

    localCast->success = true;
    localCast->pressed = false;
    localCast->shouldSend = true;
    localCast->target = getTarget(target);
}

Cast *MechanicsHelper::getDedicatedCast(const MWWorld::Ptr& ptr)
{
    if (mwmp::PlayerList::isDedicatedPlayer(ptr))
        return &mwmp::PlayerList::getPlayer(ptr)->cast;
    else if (mwmp::Main::get().getCellController()->isDedicatedActor(ptr))
    {
        auto* a = mwmp::Main::get().getCellController()->getDedicatedActor(ptr);
        if (a) return &a->cast;
        else LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "getDedicatedCast: getDedicatedActor nullptr for %s", ptr.getCellRef().getRefId().toDebugString().c_str());
    }
    return nullptr;
}

MWWorld::Ptr MechanicsHelper::getPlayerPtr(const Target& target)
{
    if (target.guid == mwmp::Main::get().getLocalPlayer()->guid)
    {
        return MWMechanics::getPlayer();
    }
    else
    {
        mwmp::DedicatedPlayer* dedicatedPlayer = mwmp::PlayerList::getPlayer(target.guid);

        if (dedicatedPlayer != nullptr)
        {
            return dedicatedPlayer->getPtr();
        }
    }

    return nullptr;
}

// (coop 0.52, P101) The actor a Target designates on this client. Unlike an actor id, it cannot be mistaken for
// another actor: actor ids are local counters and may collide between the local player and a player copy
MWWorld::Ptr MechanicsHelper::getTargetActorPtr(const mwmp::Target& target)
{
    MWWorld::Ptr targetPtr;

    if (target.isPlayer)
    {
        targetPtr = getPlayerPtr(target);
    }
    else
    {
        auto controller = mwmp::Main::get().getCellController();
        if (controller->isLocalActor(target.refNum, target.mpNum))
        {
            auto* la = controller->getLocalActor(target.refNum, target.mpNum);
            if (la) targetPtr = la->getPtr();
            else LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "MechanicsHelper::getTargetActorPtr: getLocalActor nullptr for %i-%i", target.refNum, target.mpNum);
        }
        else if (controller->isDedicatedActor(target.refNum, target.mpNum))
        {
            auto* da = controller->getDedicatedActor(target.refNum, target.mpNum);
            if (da) targetPtr = da->getPtr();
            else LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "MechanicsHelper::getTargetActorPtr: getDedicatedActor nullptr for %i-%i", target.refNum, target.mpNum);
        }
    }

    return targetPtr;
}

/*
    Start of tes3mp addition

    (coop 0.52) Tool wear was never sent in 0.8.1, so a used hammer, lockpick or probe came back new
    after reconnecting. Replace the tool's stack on the server with one carrying the new charge.
*/
void MechanicsHelper::wearTool(const MWWorld::Ptr& tool, int usesLeft, bool sendToServer)
{
    mwmp::Item oldTool = getItem(tool, 1);
    tool.getCellRef().setCharge(usesLeft);

    if (!sendToServer)
        return;

    mwmp::LocalPlayer* localPlayer = mwmp::Main::get().getLocalPlayer();

    if (usesLeft > 0)
        localPlayer->sendItemChange(getItem(tool, 1), mwmp::InventoryChanges::ADD);
    localPlayer->sendItemChange(oldTool, mwmp::InventoryChanges::REMOVE);
}
/* End of tes3mp addition */

/*
    Start of tes3mp addition

    (coop 0.52) Killer and death reporting, called from single hooks in the engine
*/
void MechanicsHelper::recordKiller(const MWWorld::Ptr& victim, const MWWorld::Ptr& killer)
{
    if (victim.isEmpty() || killer.isEmpty())
        return;

    if (victim == MWMechanics::getPlayer())
    {
        mwmp::LocalPlayer* localPlayer = mwmp::Main::get().getLocalPlayer();
        if (isEmptyTarget(localPlayer->killer))
            localPlayer->killer = getTarget(killer);
    }
    else if (mwmp::Main::get().getCellController()->isLocalActor(victim))
    {
        mwmp::LocalActor* localActor = mwmp::Main::get().getCellController()->getLocalActor(victim);
        if (localActor && isEmptyTarget(localActor->killer))
            localActor->killer = getTarget(killer);
    }
}

namespace
{
    // Timestamps sent with the additions of this client's active spell instances, by active spell id
    std::map<ESM::RefId, MWWorld::TimeStamp> sSentActiveSpellStamps;
}

MWWorld::TimeStamp MechanicsHelper::stampActiveSpellAddition(const ESM::RefId& activeSpellId)
{
    MWWorld::TimeStamp stamp = MWBase::Environment::get().getWorld()->getTimeStamp();
    // Two instances added at the same game time (same frame) still need distinct identities
    bool taken = true;
    while (taken)
    {
        taken = false;
        for (const auto& [id, sent] : sSentActiveSpellStamps)
        {
            if (sent.getDay() == stamp.getDay() && std::abs(sent.getHour() - stamp.getHour()) < 0.00005f)
            {
                stamp = MWWorld::TimeStamp(stamp.getHour() + 0.0001f, stamp.getDay());
                taken = true;
                break;
            }
        }
    }
    // Instances ended otherwise than by expiry (dispel, death...) are never taken back: keep the table bounded
    if (sSentActiveSpellStamps.size() >= 512)
        sSentActiveSpellStamps.erase(sSentActiveSpellStamps.begin());
    sSentActiveSpellStamps[activeSpellId] = stamp;
    return stamp;
}

MWWorld::TimeStamp MechanicsHelper::takeActiveSpellStamp(const ESM::RefId& activeSpellId)
{
    auto it = sSentActiveSpellStamps.find(activeSpellId);
    if (it == sSentActiveSpellStamps.end())
    {
        if (!activeSpellId.is<ESM::StringRefId>())
            return MWWorld::TimeStamp(); // identifiant genere : ni envoye ici, ni copie reseau (P55)
        // Instance restored by the server (reconnection) or received before taking authority over an actor: its id
        // carries the token chosen at its addition (see networkActiveSpellId), which the server kept
        const std::string& key = activeSpellId.getRefIdString();
        const std::size_t at = key.rfind('@');
        int day = 0;
        double hour = 0;
        if (key.rfind("net:", 0) == 0 && at != std::string::npos && std::sscanf(key.c_str() + at, "@%d:%lf", &day, &hour) == 2)
            return MWWorld::TimeStamp(static_cast<float>(hour), day);
        return MWWorld::TimeStamp();
    }
    const MWWorld::TimeStamp stamp = it->second;
    sSentActiveSpellStamps.erase(it);
    return stamp;
}

ESM::RefId MechanicsHelper::findLocalActiveSpellByStamp(int day, double hour)
{
    for (const auto& [id, sent] : sSentActiveSpellStamps)
    {
        if (sent.getDay() == day && std::abs(sent.getHour() - hour) < 0.00005)
            return id;
    }
    return ESM::RefId();
}

ESM::RefId MechanicsHelper::networkActiveSpellId(const std::string& spellId, int day, double hour)
{
    char key[64];
    std::snprintf(key, sizeof(key), "@%d:%.4f", day, hour);
    return ESM::RefId::stringRefId("net:" + spellId + key);
}

void MechanicsHelper::sendActionSound(const MWWorld::Ptr& actor, const ESM::RefId& soundId)
{
    mwmp::ObjectList* objectList = mwmp::Main::get().getNetworking()->getObjectList();
    objectList->reset();
    objectList->packetOrigin = mwmp::CLIENT_GAMEPLAY;
    objectList->addObjectSound(actor, soundId.getRefIdString(), 1.0, 1.0);
    objectList->sendObjectSound();
}

static bool sSpellsActiveRemovalMuted = false;

MechanicsHelper::SpellsActiveRemovalMute::SpellsActiveRemovalMute()
    : mPrevious(sSpellsActiveRemovalMuted)
{
    sSpellsActiveRemovalMuted = true;
}

MechanicsHelper::SpellsActiveRemovalMute::~SpellsActiveRemovalMute()
{
    sSpellsActiveRemovalMuted = mPrevious;
}

void MechanicsHelper::sendSpellsActiveRemoval(const MWWorld::Ptr& ptr, const ESM::RefId& spellId, const ESM::RefId& activeSpellId)
{
    if (sSpellsActiveRemovalMuted)
        return;
    const std::string id = spellId.is<ESM::StringRefId>() || spellId.empty() ? spellId.getRefIdString() : spellId.serializeText();
    const bool stacking = isStackingSpell(id);
    // The timestamp sent with this instance's addition: it tells the others (and the server) which instance ended
    const MWWorld::TimeStamp stamp = takeActiveSpellStamp(activeSpellId);

    if (ptr == MWMechanics::getPlayer())
        mwmp::Main::get().getLocalPlayer()->sendSpellsActiveRemoval(id, stacking, stamp);
    else if (mwmp::Main::get().getCellController()->isLocalActor(ptr))
    {
        if (mwmp::LocalActor* localActor = mwmp::Main::get().getCellController()->getLocalActor(ptr))
            localActor->sendSpellsActiveRemoval(id, stacking, stamp);
    }
}

void MechanicsHelper::sendLocalDeath(const MWWorld::Ptr& ptr, int deathState)
{
    if (ptr == MWMechanics::getPlayer())
    {
        mwmp::LocalPlayer* localPlayer = mwmp::Main::get().getLocalPlayer();
        if (!localPlayer->waitingForResurrect)
            localPlayer->sendDeath(static_cast<char>(deathState));
    }
    else if (!ptr.getClass().getCreatureStats(ptr).isDeathAnimationFinished()
        && mwmp::Main::get().getCellController()->isLocalActor(ptr))
    {
        if (mwmp::LocalActor* localActor = mwmp::Main::get().getCellController()->getLocalActor(ptr))
            localActor->sendDeath(static_cast<char>(deathState));
    }
}

void MechanicsHelper::updateLocalDirection(const MWWorld::Ptr& ptr, const float position[3], const float rotation[3])
{
    ESM::Position* direction = nullptr;
    if (ptr == MWMechanics::getPlayer())
        direction = &mwmp::Main::get().getLocalPlayer()->direction;
    else if (mwmp::Main::get().getCellController()->isLocalActor(ptr))
    {
        if (mwmp::LocalActor* localActor = mwmp::Main::get().getCellController()->getLocalActor(ptr))
            direction = &localActor->direction;
    }
    if (!direction)
        return;
    for (int i = 0; i < 3; ++i)
    {
        direction->pos[i] = position[i];
        direction->rot[i] = rotation[i];
    }
}

bool MechanicsHelper::resolveBlock(const MWWorld::Ptr& attacker, bool rolledBlock)
{
    if (mwmp::Attack* localAttack = getLocalAttack(attacker))
    {
        localAttack->block = rolledBlock;
        return rolledBlock;
    }
    if (mwmp::Attack* dedicatedAttack = getDedicatedAttack(attacker))
        return dedicatedAttack->block;
    return rolledBlock;
}

void MechanicsHelper::updateRangedAttack(const MWWorld::Ptr& actor, const MWWorld::Ptr& weapon, const MWWorld::Ptr& ammo,
    float& attackStrength, osg::Vec3f& launchPos, osg::Quat& orient)
{
    if (mwmp::Attack* localAttack = getLocalAttack(actor))
    {
        // Several projectiles can be in the air at once, so the weapon and ammo travel with each shot
        localAttack->attackStrength = attackStrength;
        localAttack->rangedWeaponId = MechanicsHelper::netId(weapon.getCellRef().getRefId());
        localAttack->rangedAmmoId = ammo.isEmpty() ? std::string() : MechanicsHelper::netId(ammo.getCellRef().getRefId());
        localAttack->projectileOrigin.origin[0] = launchPos.x();
        localAttack->projectileOrigin.origin[1] = launchPos.y();
        localAttack->projectileOrigin.origin[2] = launchPos.z();
        localAttack->projectileOrigin.orientation[0] = orient.x();
        localAttack->projectileOrigin.orientation[1] = orient.y();
        localAttack->projectileOrigin.orientation[2] = orient.z();
        localAttack->projectileOrigin.orientation[3] = orient.w();
        localAttack->shouldSend = true;
    }
    else if (mwmp::Attack* dedicatedAttack = getDedicatedAttack(actor))
    {
        attackStrength = dedicatedAttack->attackStrength;
        launchPos = osg::Vec3f(dedicatedAttack->projectileOrigin.origin[0], dedicatedAttack->projectileOrigin.origin[1],
            dedicatedAttack->projectileOrigin.origin[2]);
        orient = osg::Quat(dedicatedAttack->projectileOrigin.orientation[0], dedicatedAttack->projectileOrigin.orientation[1],
            dedicatedAttack->projectileOrigin.orientation[2], dedicatedAttack->projectileOrigin.orientation[3]);
    }
}

void MechanicsHelper::updatePlayerAttack(const MWWorld::Ptr& player, bool attackingOrSpell)
{
    if (player.getClass().getNpcStats(player).getDrawState() != MWMechanics::DrawState::Weapon)
        return;

    mwmp::Attack* localAttack = getLocalAttack(player);
    if (localAttack == nullptr || localAttack->pressed == attackingOrSpell)
        return;

    resetAttack(localAttack);
    localAttack->type = isUsingRangedWeapon(player) ? mwmp::Attack::RANGED : mwmp::Attack::MELEE;
    localAttack->pressed = attackingOrSpell;

    // Prepare this attack for sending as long as it's not a ranged attack that's being released, because the final
    // attackStrength for that comes from WeaponAnimation, to have the correct projectile speed
    if (localAttack->type == mwmp::Attack::MELEE || attackingOrSpell)
        localAttack->shouldSend = true;
}

void MechanicsHelper::sendActorCellChangeIfMoved(const MWWorld::Ptr& actor, const ESM::Cell& originalCell,
    const ESM::Cell& targetCell, const ESM::Position& targetPos)
{
    // Bloc 0.8.1 de OpPositionCell, perdu a la fusion : envoye que l'on ait l'autorite ou non, le serveur decide
    // Le joueur local a ses propres paquets (ID_PLAYER_CELL_CHANGE)
    if (!actor.getClass().isActor() || actor.getCell() == nullptr || actor == MWMechanics::getPlayer())
        return;
    // P30 : chez l'autorite, le LocalActor envoie deja son changement de cellule ; un joueur distant n'est pas un
    // acteur de cellule (son identifiant est genere) et ne doit pas partir en ID_ACTOR_CELL_CHANGE
    if (mwmp::Main::get().getCellController()->isLocalActor(actor) || mwmp::PlayerList::isDedicatedPlayer(actor))
        return;
    // Cellule demandee, pas cellule reelle : sans autorite, le deplacement local est refuse (P23)
    if (mwmp::Main::get().getCellController()->isSameCell(originalCell, targetCell))
        return;

    mwmp::BaseActor baseActor;
    baseActor.refNum = actor.getCellRef().getMpRefNum();
    baseActor.mpNum = actor.getCellRef().getMpNum();
    baseActor.cell = targetCell;
    baseActor.position = targetPos;
    baseActor.isFollowerCellChange = true;

    mwmp::ActorList* actorList = mwmp::Main::get().getNetworking()->getActorList();
    actorList->reset();
    actorList->cell = originalCell;

    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Sending ID_ACTOR_CELL_CHANGE about %s %i-%i to server",
        actor.getCellRef().getRefId().toDebugString().c_str(), baseActor.refNum, baseActor.mpNum);
    LOG_APPEND(TimedLog::LOG_INFO, "- Moved from %s to %s", actorList->cell.getDescription().c_str(),
        baseActor.cell.getDescription().c_str());

    actorList->addCellChangeActor(baseActor);
    actorList->sendCellChangeActors();
}

bool MechanicsHelper::isActorCollisionDisabled(const MWWorld::Ptr& ptr)
{
    // Comme 0.8.1 : joueurs distants selon hasPlayerCollision, autres acteurs (joueur local compris) selon hasActorCollision
    const mwmp::BaseWorldstate* worldstate = mwmp::Main::get().getNetworking()->getWorldstate();
    if (mwmp::PlayerList::isDedicatedPlayer(ptr))
        return !worldstate->hasPlayerCollision;
    return !worldstate->hasActorCollision;
}

void MechanicsHelper::addPlacedObjectCollision(const MWWorld::Ptr& ptr, const std::string& mesh,
    const osg::Quat& rotation, MWPhysics::PhysicsSystem& physics)
{
    if (mesh.empty())
        return;
    // Same classes as in 0.8.1
    const unsigned int type = ptr.getType();
    if (type != ESM::Apparatus::sRecordId && type != ESM::Armor::sRecordId && type != ESM::Book::sRecordId
        && type != ESM::Clothing::sRecordId && type != ESM::Ingredient::sRecordId
        && type != ESM::Miscellaneous::sRecordId && type != ESM::Potion::sRecordId && type != ESM::Repair::sRecordId
        && type != ESM::Weapon::sRecordId)
        return;
    mwmp::BaseWorldstate* worldstate = mwmp::Main::get().getNetworking()->getWorldstate();
    // Appele pour chaque objet insere : tests bon marche d'abord
    if (!worldstate->hasPlacedObjectCollision && worldstate->enforcedCollisionRefIds.empty())
        return;
    // Identifiants sans tenir compte de la casse : le serveur les envoie tels que tapes, le moteur garde ceux des donnees.
    // Un enregistrement cree par un mod Lua a un identifiant genere, que getRefIdString refuse (exception)
    const ESM::RefId& id = ptr.getCellRef().getRefId();
    bool enforced = false;
    if (id.is<ESM::StringRefId>())
    {
        const std::string& refId = id.getRefIdString();
        enforced = std::any_of(worldstate->enforcedCollisionRefIds.begin(), worldstate->enforcedCollisionRefIds.end(),
            [&](const std::string& enforcedId) { return Misc::StringUtils::ciEqual(enforcedId, refId); });
    }
    if (!worldstate->hasPlacedObjectCollision && !enforced)
        return;
    physics.addObject(ptr, VFS::Path::Normalized(mesh), rotation,
        worldstate->useActorCollisionForPlacedObjects ? MWPhysics::CollisionType_Actor : MWPhysics::CollisionType_World);
}

ESM::RefId MechanicsHelper::getDoorDestinationCell(const ESM::RefId& destCell)
{
    const auto& overrides = mwmp::Main::get().getNetworking()->getWorldstate()->destinationOverrides;
    if (overrides.empty())
        return destCell;
    MWWorld::WorldModel* worldModel = MWBase::Environment::get().getWorldModel();
    const MWWorld::CellStore* store = worldModel->findCell(destCell);
    if (store == nullptr)
        return destCell;
    // Keys are cell descriptions, as the server scripts write them ("Balmora, maison de Vori", "-2, -9")
    const auto it = overrides.find(store->getCell()->getEsm3().getShortDescription());
    if (it == overrides.end())
        return destCell;
    const MWWorld::CellStore* target = worldModel->findCell(it->second);
    if (target == nullptr)
        return destCell;
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Door destination %s replaced by %s (server override)",
        it->first.c_str(), it->second.c_str());
    return target->getCell()->getId();
}

// P77, D4 (T80): the attacker hears and sees the hit land through the hit result sent by the victim's owner
// (mwmp/HitResult.cpp), not by a replay of its own: one result per hit, with the damage after armor and its armor piece.
bool MechanicsHelper::redirectHitToVictimOwner(const MWWorld::Ptr& attacker, const MWWorld::Ptr& victim, float damage,
    const osg::Vec3f& hitPosition, bool successful, MWMechanics::DamageSourceType sourceType, bool isHealth)
{
    if (victim.isEmpty() || victim == MWMechanics::getPlayer())
        return false;
    if (!mwmp::PlayerList::isDedicatedPlayer(victim) && !mwmp::Main::get().getCellController()->isDedicatedActor(victim))
        return false;

    mwmp::Attack* localAttack = getLocalAttack(attacker);
    // A copy attacking a copy: the hit is computed by the attacker's owner, nothing to send from here
    if (localAttack == nullptr)
        return true;
    // Missed melee strike: already sent by Npc/Creature::hit
    if (!successful && sourceType != MWMechanics::DamageSourceType::Ranged)
        return true;

    localAttack->pressed = false;
    localAttack->isHit = true;
    localAttack->success = successful;
    localAttack->damage = successful ? damage : 0.f;
    localAttack->knockdown = false; // decided by the victim's Lua (applyStagger)
    localAttack->hitPosition = getPositionFromVector(hitPosition); // P15: impact point at the victim
    assignAttackTarget(localAttack, victim);
    localAttack->shouldSend = true;
    // T80 (latency): the local player's hit leaves now, not at the next frame's network update
    if (attacker == MWMechanics::getPlayer())
        mwmp::Main::get().getLocalPlayer()->updateAttackOrCast();

    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Hit on %s redirected to its owner: success %s, raw damage %f",
        std::string(victim.getClass().getName(victim)).c_str(), successful ? "true" : "false", localAttack->damage);

    mwmp::ObjectList* objectList = mwmp::Main::get().getNetworking()->getObjectList();
    objectList->reset();
    objectList->packetOrigin = mwmp::CLIENT_GAMEPLAY;
    objectList->addObjectHit(victim, attacker, *localAttack);
    objectList->sendObjectHit();

    mwmp::HitResult::predict(attacker, victim, successful, damage, isHealth, sourceType); // T80: sure hit sound only
    return true;
}

float MechanicsHelper::getDeathStartPoint(const MWWorld::Ptr& ptr, float startpoint)
{
    mwmp::CellController* cellController = mwmp::Main::get().getCellController();
    if (ptr.getClass().getCreatureStats(ptr).isDeathAnimationFinished()
        && (cellController->isLocalActor(ptr) || cellController->isDedicatedActor(ptr)))
        return 1.f;
    return startpoint;
}

bool MechanicsHelper::getRemoteDeathState(const MWWorld::Ptr& ptr, int& deathState)
{
    if (mwmp::PlayerList::isDedicatedPlayer(ptr))
    {
        deathState = mwmp::PlayerList::getPlayer(ptr)->deathState;
        return true;
    }
    mwmp::CellController* cellController = mwmp::Main::get().getCellController();
    if (cellController->hasQueuedDeathState(ptr))
    {
        deathState = static_cast<int>(cellController->getQueuedDeathState(ptr));
        cellController->clearQueuedDeathState(ptr);
        return true;
    }
    return false;
}
/* End of tes3mp addition */

mwmp::Item MechanicsHelper::getItem(const MWWorld::Ptr& itemPtr, int count)
{
    mwmp::Item item;

    if (itemPtr.getClass().isGold(itemPtr))
        item.refId = MWWorld::ContainerStore::sGoldId.getRefIdString();
    else
        item.refId = MechanicsHelper::netId(itemPtr.getCellRef().getRefId());

    item.count = count;
    item.charge = itemPtr.getCellRef().getCharge();
    item.enchantmentCharge = itemPtr.getCellRef().getEnchantmentCharge();
    item.soul = MechanicsHelper::netId(itemPtr.getCellRef().getSoul());

    return item;
}

mwmp::Target MechanicsHelper::getTarget(const MWWorld::Ptr& ptr)
{
    mwmp::Target target;
    clearTarget(target);

    if (!ptr.isEmpty())
    {
        if (ptr == MWMechanics::getPlayer())
        {
            target.isPlayer = true;
            target.guid = mwmp::Main::get().getLocalPlayer()->guid;
        }
        else if (mwmp::PlayerList::isDedicatedPlayer(ptr))
        {
            target.isPlayer = true;
            target.guid = mwmp::PlayerList::getPlayer(ptr)->guid;
        }
        else
        {
            MWWorld::CellRef *ptrRef = &ptr.getCellRef();

            if (ptrRef)
            {
                target.isPlayer = false;
                target.refId = ptrRef->getRefId().getRefIdString();
                target.refNum = ptrRef->getMpRefNum();
                target.mpNum = ptrRef->getMpNum();
                target.name = std::string(ptr.getClass().getName(ptr));
            }
        }
    }

    return target;
}

void MechanicsHelper::clearTarget(mwmp::Target& target)
{
    target.isPlayer = false;
    target.refId.clear();
    target.refNum = -1;
    target.mpNum = -1;

    target.name.clear();
}

bool MechanicsHelper::isEmptyTarget(const mwmp::Target& target)
{
    if (target.isPlayer == false && target.refId.empty())
        return true;

    return false;
}

void MechanicsHelper::assignAttackTarget(Attack* attack, const MWWorld::Ptr& target)
{
    if (target == MWMechanics::getPlayer())
    {
        attack->target.isPlayer = true;
        attack->target.guid = mwmp::Main::get().getLocalPlayer()->guid;
    }
    else if (mwmp::PlayerList::isDedicatedPlayer(target))
    {
        attack->target.isPlayer = true;
        attack->target.guid = mwmp::PlayerList::getPlayer(target)->guid;
    }
    else
    {
        MWWorld::CellRef *targetRef = &target.getCellRef();

        attack->target.isPlayer = false;
        attack->target.refId = targetRef->getRefId().getRefIdString();
        attack->target.refNum = targetRef->getMpRefNum();
        attack->target.mpNum = targetRef->getMpNum();
    }
}

void MechanicsHelper::resetAttack(Attack* attack)
{
    attack->isHit = false;
    attack->success = false;
    attack->knockdown = false;
    attack->block = false;
    attack->applyWeaponEnchantment = false;
    attack->applyAmmoEnchantment = false;
    attack->hitPosition.pos[0] = attack->hitPosition.pos[1] = attack->hitPosition.pos[2] = 0;
    attack->target.guid = RakNet::RakNetGUID();
    attack->target.refId.clear();
    attack->target.refNum = 0;
    attack->target.mpNum = 0;
}

void MechanicsHelper::resetCast(Cast* cast)
{
    cast->isHit = false;
    cast->success = false;
    cast->target.guid = RakNet::RakNetGUID();
    cast->target.refId.clear();
    cast->target.refNum = 0;
    cast->target.mpNum = 0;
}

bool MechanicsHelper::getSpellSuccess(std::string spellId, const MWWorld::Ptr& caster)
{
    return Misc::Rng::roll0to99() < MWMechanics::getSpellSuccessChance(ESM::RefId::stringRefId(spellId), caster, nullptr, true, false);
}

bool MechanicsHelper::isTeamMember(const MWWorld::Ptr& playerChecked, const MWWorld::Ptr& playerWithTeam)
{
    bool isTeamMember = false;
    bool playerCheckedIsLocal = playerChecked == MWMechanics::getPlayer();
    bool playerCheckedIsDedicated = !playerCheckedIsLocal ? mwmp::PlayerList::isDedicatedPlayer(playerChecked) : false;
    bool playerWithTeamIsLocal = !playerCheckedIsLocal ? playerWithTeam == MWMechanics::getPlayer() : false;
    bool playerWithTeamIsDedicated = !playerWithTeamIsLocal ? mwmp::PlayerList::isDedicatedPlayer(playerWithTeam) : false;

    if (playerCheckedIsLocal || playerCheckedIsDedicated)
    {
        if (playerWithTeamIsLocal || playerWithTeamIsDedicated)
        {
            RakNet::RakNetGUID playerCheckedGuid;

            if (playerCheckedIsLocal)
                playerCheckedGuid = mwmp::Main::get().getLocalPlayer()->guid;
            else
                playerCheckedGuid = PlayerList::getPlayer(playerChecked)->guid;

            if (playerWithTeamIsLocal)
                isTeamMember = Utils::vectorContains(mwmp::Main::get().getLocalPlayer()->alliedPlayers, playerCheckedGuid);
            else
                isTeamMember = Utils::vectorContains(PlayerList::getPlayer(playerWithTeam)->alliedPlayers, playerCheckedGuid);
        }
    }

    return isTeamMember;
}

bool MechanicsHelper::isCoopSetting(const std::string& name)
{
    return name == SETTING_ALLOW_PVP || name == SETTING_ALLOW_PVP_IN_TEAM
        || name == mwmp::Networking::CLIENT_ONLY_MODS_SETTING;
}

bool MechanicsHelper::getCoopSetting(const std::string& name, bool defaultValue)
{
    const auto& settings = mwmp::Main::get().getLocalPlayer()->gameSettings;
    const auto it = settings.find(name);
    if (it == settings.end())
        return defaultValue;
    return it->second != "false" && it->second != "0";
}

namespace
{
    // Updates the cached typed value if the setting exists with this type (Settings::find throws for another type
    // and returns nullptr for an unknown setting)
    template <class T>
    bool setCachedSetting(std::string_view category, std::string_view name)
    {
        try
        {
            Settings::SettingValue<T>* setting = Settings::find<T>(category, name);
            if (setting == nullptr)
                return false;
            setting->set(Settings::Manager::get<T>(name, category));
            return true;
        }
        catch (const std::invalid_argument&)
        {
            return false;
        }
    }

    constexpr std::string_view sGameCategory = "Game";

    // P68/P70: gives the cached value read by the engine the wanted value without touching the player's settings
    // (settings.cfg): their entry is put back as it was (or removed if they had none). False if the setting is
    // unknown or of an unhandled type (bool, int, float). Depends on Settings::Manager internals (mUserSettings):
    // to review at the next change of OpenMW settings (T55, F8)
    bool setCachedOnly(const std::string& name, const std::string& value)
    {
        auto& userSettings = Settings::Manager::mUserSettings;
        const Settings::CategorySetting key(std::string(sGameCategory), name);
        const auto found = userSettings.find(key);
        const std::optional<std::string> playerValue
            = found != userSettings.end() ? std::optional<std::string>(found->second) : std::nullopt;

        bool applied = false;
        try
        {
            Settings::Manager::setString(name, sGameCategory, value);
            applied = setCachedSetting<bool>(sGameCategory, name) || setCachedSetting<int>(sGameCategory, name)
                || setCachedSetting<float>(sGameCategory, name);
        }
        catch (...)
        {
            if (playerValue)
                userSettings[key] = *playerValue;
            else
                userSettings.erase(key);
            Settings::Manager::resetPendingChanges({ key });
            throw;
        }
        if (playerValue)
            userSettings[key] = *playerValue;
        else
            userSettings.erase(key);
        Settings::Manager::resetPendingChanges({ key });
        return applied;
    }

    // Settings enforced by the current server, to give back to the player when changing or leaving servers
    std::set<std::string> sServerGameSettings;
}

void MechanicsHelper::applyServerGameSetting(const std::string& name, const std::string& value)
{
    try
    {
        if (setCachedOnly(name, value))
        {
            sServerGameSettings.insert(name);
            LOG_APPEND(TimedLog::LOG_INFO, "- game setting \"%s\" applied for this server: %s", name.c_str(),
                value.c_str());
        }
        else
            LOG_APPEND(TimedLog::LOG_WARN, "- game setting \"%s\" is unknown or not of a simple type, ignored",
                name.c_str());
    }
    catch (const std::exception& e)
    {
        LOG_APPEND(TimedLog::LOG_WARN, "- game setting \"%s\" = \"%s\" rejected: %s", name.c_str(), value.c_str(),
            e.what());
    }
}

void MechanicsHelper::restorePlayerGameSettings()
{
    for (const std::string& name : sServerGameSettings)
    {
        try
        {
            // Player's value: their own in settings.cfg, otherwise the default value
            setCachedOnly(name, Settings::Manager::getString(name, sGameCategory));
        }
        catch (const std::exception& e)
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Game setting \"%s\" could not be restored: %s", name.c_str(),
                e.what());
        }
    }
    if (!sServerGameSettings.empty())
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Restored the player's own value of %zu game setting(s)",
            sServerGameSettings.size());
    sServerGameSettings.clear();
}

bool MechanicsHelper::isPvpBlocked(const MWWorld::Ptr& attacker, const MWWorld::Ptr& victim)
{
    if (attacker.isEmpty() || victim.isEmpty() || attacker == victim)
        return false;
    const MWWorld::Ptr localPlayer = MWMechanics::getPlayer();
    const auto isPlayer = [&](const MWWorld::Ptr& ptr) { return ptr == localPlayer || PlayerList::isDedicatedPlayer(ptr); };
    if (!isPlayer(attacker) || !isPlayer(victim))
        return false;
    if (!getCoopSetting(SETTING_ALLOW_PVP, true))
        return true;
    const bool sameTeam = isTeamMember(victim, attacker) || isTeamMember(attacker, victim);
    return sameTeam && !getCoopSetting(SETTING_ALLOW_PVP_IN_TEAM, true);
}

namespace
{
    constexpr float sScriptedTransformInterval = 0.25f;

    struct PendingTransform
    {
        bool moved = false;
        bool rotated = false;
        float sinceSent = sScriptedTransformInterval; // first change goes out at once
    };

    std::map<ESM::RefNum, PendingTransform> sPendingTransforms;

    // Last "stop combat" sent per copied actor (sendStopCombat, at most one per second)
    std::map<ESM::RefNum, std::chrono::steady_clock::time_point> sStopCombatLastSent;

    void sendTransform(const MWWorld::Ptr& ptr, PendingTransform& pending)
    {
        mwmp::ObjectList* objectList = mwmp::Main::get().getNetworking()->getObjectList();
        if (pending.moved)
        {
            objectList->reset();
            objectList->packetOrigin = mwmp::CLIENT_GAMEPLAY;
            objectList->addObjectMove(ptr);
            objectList->sendObjectMove();
        }
        if (pending.rotated)
        {
            objectList->reset();
            objectList->packetOrigin = mwmp::CLIENT_GAMEPLAY;
            objectList->addObjectRotate(ptr);
            objectList->sendObjectRotate();
        }
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[TRANSFORM] sent%s%s of %s after %.2f s", pending.moved ? " move" : "",
            pending.rotated ? " rotate" : "", ptr.getCellRef().getRefId().toDebugString().c_str(), pending.sinceSent);
        pending.moved = pending.rotated = false;
        pending.sinceSent = 0.f;
    }
}

void MechanicsHelper::queueScriptedTransform(const MWWorld::Ptr& ptr, bool moved, bool rotated)
{
    if (ptr.isEmpty() || !ptr.isInCell() || ptr.getClass().isActor() || !mwmp::Main::get().getLocalPlayer()->isLoggedIn())
        return;
    const ESM::RefNum refNum = ptr.getCellRef().getRefNum();
    if (!refNum.hasContentFile() && refNum.mIndex == 0)
        return;
    PendingTransform& pending = sPendingTransforms[refNum];
    pending.moved |= moved;
    pending.rotated |= rotated;
    if (pending.sinceSent >= sScriptedTransformInterval)
        sendTransform(ptr, pending);
}

void MechanicsHelper::updateScriptedTransforms(float dt)
{
    for (auto it = sPendingTransforms.begin(); it != sPendingTransforms.end();)
    {
        PendingTransform& pending = it->second;
        pending.sinceSent += dt;
        if ((pending.moved || pending.rotated) && pending.sinceSent >= sScriptedTransformInterval)
        {
            // Looked up again: the object may have changed cell or been unloaded since
            const MWWorld::Ptr ptr = MWBase::Environment::get().getWorldModel()->getPtr(it->first);
            if (!ptr.isEmpty() && ptr.isInCell())
                sendTransform(ptr, pending);
            else
                pending.moved = pending.rotated = false;
        }
        if (!pending.moved && !pending.rotated && pending.sinceSent > 5.f)
            it = sPendingTransforms.erase(it);
        else
            ++it;
    }
}

bool MechanicsHelper::removePvpBlockedEffects(const MWWorld::Ptr& target, MWMechanics::ActiveSpells::ActiveSpellParams& params)
{
    const MWWorld::Ptr caster = MWBase::Environment::get().getWorldModel()->getPtr(params.getCaster());
    if (!isPvpBlocked(caster, target))
        return true;
    const auto& store = MWBase::Environment::get().getESMStore()->get<ESM::MagicEffect>();
    auto& effects = params.getEffects();
    const std::size_t before = effects.size();
    effects.erase(std::remove_if(effects.begin(), effects.end(), [&](const MWMechanics::ActiveSpells::ActiveEffect& effect) {
        const ESM::MagicEffect* magicEffect = store.search(effect.mEffectId);
        return magicEffect != nullptr && (magicEffect->mData.mFlags & ESM::MagicEffect::Harmful);
    }), effects.end());
    if (effects.size() != before)
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Ignored %d harmful effect(s) of %s: PvP not allowed by the server",
            (int)(before - effects.size()), params.getSourceSpellId().toDebugString().c_str());
    return !effects.empty();
}

void MechanicsHelper::sendStopCombat(const MWWorld::Ptr& actor, bool wasInCombat)
{
    if (actor.isEmpty() || !actor.isInCell() || !mwmp::Main::get().getLocalPlayer()->isLoggedIn())
        return;
    if (!wasInCombat)
    {
        if (!mwmp::Main::get().getCellController()->isDedicatedActor(actor))
            return;
        const auto now = std::chrono::steady_clock::now();
        auto& last = sStopCombatLastSent[actor.getCellRef().getRefNum()];
        if (now - last < std::chrono::seconds(1))
            return;
        last = now;
    }
    mwmp::BaseActor baseActor;
    baseActor.refNum = actor.getCellRef().getMpRefNum();
    baseActor.mpNum = actor.getCellRef().getMpNum();
    baseActor.aiAction = mwmp::BaseActorList::COMBAT;
    baseActor.hasAiTarget = false;

    mwmp::ActorList* actorList = mwmp::Main::get().getNetworking()->getActorList();
    actorList->reset();
    actorList->cell = actor.getCell()->getCell()->getEsm3();
    actorList->addAiActor(baseActor);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Sending ID_ACTOR_AI stop combat about %s %i-%i",
        actor.getCellRef().getRefId().toDebugString().c_str(), baseActor.refNum, baseActor.mpNum);
    actorList->sendAiActors();
}

// P75: the attacker aims at a copy that can be late: the victim may have been resurrected, teleported or gone through
// a door while the hit travelled. Only the victim's owner knows where it is. True when a victim simulated here is not in
// the attacker's cell (any cell of the same exterior), or is far from the impact point.
static bool isVictimOutOfReach(const MWWorld::Ptr& attacker, const MWWorld::Ptr& victim, const osg::Vec3f& hitPosition)
{
    if (victim.isEmpty()
        || (victim != MWMechanics::getPlayer() && !mwmp::Main::get().getCellController()->isLocalActor(victim)))
        return false;

    // The impact point is on the victim's body (about 130 units high), and a legitimate victim has moved since: 1024
    // units (about 15 m) cover the fastest normal run (550 units/s) for more than 1.5 s of delay. Resurrections and
    // teleports go much further.
    constexpr float maxDistance = 1024.f;

    const MWWorld::Cell& attackerCell = *attacker.getCell()->getCell();
    const MWWorld::Cell& victimCell = *victim.getCell()->getCell();
    const bool sameSpace = attacker.getCell() == victim.getCell()
        || (attackerCell.isExterior() && victimCell.isExterior()
            && attackerCell.getWorldSpace() == victimCell.getWorldSpace());
    const float distance = (victim.getRefData().getPosition().asVec3() - hitPosition).length();

    if (sameSpace && distance <= maxDistance)
        return false;

    LOG_APPEND(TimedLog::LOG_INFO, "- hit ignored: victim out of reach (%s cell, %f units from the impact point)",
        sameSpace ? "same" : "other", distance);
    return true;
}

void MechanicsHelper::processAttack(Attack attack, const MWWorld::Ptr& attacker)
{
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Processing attack from %s of type %i (%s), pressed %s, success %s, block %s, damage %f",
        std::string(attacker.getClass().getName(attacker)).c_str(), attack.type, attack.attackAnimation.c_str(),
        attack.pressed ? "true" : "false", attack.success ? "true" : "false", attack.block ? "true" : "false",
        attack.damage);

    LOG_APPEND(TimedLog::LOG_VERBOSE, "- pressed: %s", attack.pressed ? "true" : "false");

    if (!attack.pressed)
    {
        LOG_APPEND(TimedLog::LOG_VERBOSE, "- success: %s", attack.success ? "true" : "false");

        if (attack.success)
            LOG_APPEND(TimedLog::LOG_VERBOSE, "- damage: %f", attack.damage);
    }
    else
    {
        if (attack.type == attack.MELEE)
            LOG_APPEND(TimedLog::LOG_VERBOSE, "- animation: %s", attack.attackAnimation.c_str());
    }

    // P86 : a copied actor's melee press is held by DedicatedActor::receiveAttackPress (called by Cell::readAttack)
    if (attack.type != attack.MELEE || !mwmp::Main::get().getCellController()->isDedicatedActor(attacker))
        MWBase::Environment::get().getMechanicsManager()->setAttackingOrSpell(attacker, attack.pressed);

    MWWorld::Ptr victim;

    if (attack.target.isPlayer)
    {
        if (attack.target.guid == mwmp::Main::get().getLocalPlayer()->guid)
            victim = MWMechanics::getPlayer();
        else if (PlayerList::getPlayer(attack.target.guid) != nullptr)
            victim = PlayerList::getPlayer(attack.target.guid)->getPtr();
    }
    else
    {
        auto controller = mwmp::Main::get().getCellController();
        if (controller->isLocalActor(attack.target.refNum, attack.target.mpNum))
            victim = controller->getLocalActor(attack.target.refNum, attack.target.mpNum)->getPtr();
        else if (controller->isDedicatedActor(attack.target.refNum, attack.target.mpNum))
            victim = controller->getDedicatedActor(attack.target.refNum, attack.target.mpNum)->getPtr();
    }

    // P8 : coup d'un joueur sur un joueur interdit par les reglages du serveur : ni degats ni enchantement
    if (attack.isHit && isPvpBlocked(attacker, victim))
    {
        LOG_APPEND(TimedLog::LOG_INFO, "- hit ignored: PvP not allowed by the server for these players");
        return;
    }

    // P75: neither damage nor enchantment for a victim that is no longer where the attacker saw it
    if (attack.isHit && isVictimOutOfReach(attacker, victim, attack.hitPosition.asVec3()))
        return;

    if (attack.isHit)
    {
        bool isRanged = attack.type == attack.RANGED;

        MWWorld::Ptr weaponPtr;
        MWWorld::Ptr ammoPtr;

        bool usedTempRangedWeapon = false;
        bool usedTempRangedAmmo = false;

        // Get the attacker's current weapon
        //
        // Note: if using hand-to-hand, the weapon is equal to inv.end()
        if (attacker.getClass().hasInventoryStore(attacker))
        {
            MWWorld::InventoryStore &inventoryStore = attacker.getClass().getInventoryStore(attacker);
            MWWorld::ContainerStoreIterator weaponSlot = inventoryStore.getSlot(
                MWWorld::InventoryStore::Slot_CarriedRight);

            weaponPtr = weaponSlot != inventoryStore.end() ? *weaponSlot : MWWorld::Ptr();

            // Is the currently selected weapon different from the one recorded for this ranged attack?
            // If so, try to find the correct one in the attacker's inventory and use it here. If it
            // no longer exists, add it back temporarily.
            if (isRanged)
            {
                if (weaponPtr.isEmpty() || !Misc::StringUtils::ciEqual(MechanicsHelper::netId(weaponPtr.getCellRef().getRefId()), attack.rangedWeaponId))
                {
                    weaponPtr = inventoryStore.search(ESM::RefId::stringRefId(attack.rangedWeaponId));

                    if (weaponPtr.isEmpty())
                    {
                        weaponPtr = *attacker.getClass().getContainerStore(attacker).add(ESM::RefId::stringRefId(attack.rangedWeaponId), 1);
                        usedTempRangedWeapon = true;
                    }
                }

                if (!attack.rangedAmmoId.empty())
                {
                    MWWorld::ContainerStoreIterator ammoSlot = inventoryStore.getSlot(
                        MWWorld::InventoryStore::Slot_Ammunition);
                    ammoPtr = ammoSlot != inventoryStore.end() ? *ammoSlot : MWWorld::Ptr();

                    if (ammoPtr.isEmpty() || !Misc::StringUtils::ciEqual(MechanicsHelper::netId(ammoPtr.getCellRef().getRefId()), attack.rangedAmmoId))
                    {
                        ammoPtr = inventoryStore.search(ESM::RefId::stringRefId(attack.rangedAmmoId));

                        if (ammoPtr.isEmpty())
                        {
                            ammoPtr = *attacker.getClass().getContainerStore(attacker).add(ESM::RefId::stringRefId(attack.rangedAmmoId), 1);
                            usedTempRangedAmmo = true;
                        }
                    }
                }
            }

            if (!weaponPtr.isEmpty() && weaponPtr.getType() != ESM::Weapon::sRecordId)
                weaponPtr = MWWorld::Ptr();
        }

        if (!weaponPtr.isEmpty())
        {
            LOG_APPEND(TimedLog::LOG_VERBOSE, "- weapon: %s\n- isRanged: %s\n- applyWeaponEnchantment: %s\n- applyAmmoEnchantment: %s",
                weaponPtr.getCellRef().getRefId().toDebugString().c_str(), isRanged ? "true" : "false", attack.applyWeaponEnchantment ? "true" : "false",
                attack.applyAmmoEnchantment ? "true" : "false");

            if (attack.applyWeaponEnchantment)
            {
                MWMechanics::CastSpell cast(attacker, victim, isRanged);
                cast.mHitPosition = attack.hitPosition.asVec3();
                cast.cast(weaponPtr, false);
            }

            if (isRanged && !ammoPtr.isEmpty() && attack.applyAmmoEnchantment)
            {
                MWMechanics::CastSpell cast(attacker, victim, isRanged);
                cast.mHitPosition = attack.hitPosition.asVec3();
                cast.cast(ammoPtr, false);
            }
        }

        if (!victim.isEmpty())
        {
            bool isHealthDamage = true;

            if (weaponPtr.isEmpty())
            {
                if (attacker.getClass().isBipedal(attacker))
                {
                    MWMechanics::CreatureStats &victimStats = victim.getClass().getCreatureStats(victim);
                    isHealthDamage = victimStats.isParalyzed() || victimStats.getKnockedDown();
                }
            }

            bool blocked = false;
            if (!isRanged)
                blocked = MWMechanics::blockMeleeAttack(attacker, victim, weaponPtr, attack.damage, 1);

            std::map<std::string, float> damages;
            damages[isHealthDamage ? "health" : "fatigue"] = attack.damage;

            const MWMechanics::DamageSourceType sourceType = isRanged
                ? MWMechanics::DamageSourceType::Ranged
                : MWMechanics::DamageSourceType::Melee;
            // P6 (CADRAGE-P5.md, option A): a victim simulated here gets the raw hit through its Lua combat scripts
            // (armor, difficulty, stagger, sound, blood, mods' handlers), as in OpenMW; a copy is updated directly
            if (victim == MWMechanics::getPlayer() || mwmp::Main::get().getCellController()->isLocalActor(victim))
            {
                int attackType = ESM::Weapon::AT_Chop;
                if (Misc::StringUtils::ciFind(attack.attackAnimation, "slash") != std::string_view::npos)
                    attackType = ESM::Weapon::AT_Slash;
                else if (Misc::StringUtils::ciFind(attack.attackAnimation, "thrust") != std::string_view::npos)
                    attackType = ESM::Weapon::AT_Thrust;
                LOG_APPEND(TimedLog::LOG_INFO, "- hit handled by the victim's Lua combat scripts");
                MWBase::Environment::get().getLuaManager()->onHit(attacker, victim, weaponPtr, ammoPtr, attackType,
                    attack.attackStrength, attack.attackStrength, attack.damage, isHealthDamage,
                    attack.hitPosition.asVec3(), attack.success, sourceType);
            }
            else
            {
                victim.getClass().onHit(victim, damages,
                    weaponPtr.isEmpty() ? ESM::RefId{} : weaponPtr.getCellRef().getRefId(), attacker, attack.success,
                    sourceType);
                // P78, D4 (T80): sounds, blood and reaction come with the hit result sent by the victim's owner
            }
        }

        // Remove temporary items that may have been added above for ranged attacks
        if (isRanged && attacker.getClass().hasInventoryStore(attacker))
        {
            MWWorld::InventoryStore &inventoryStore = attacker.getClass().getInventoryStore(attacker);

            if (usedTempRangedWeapon)
                inventoryStore.remove(weaponPtr, 1);
            
            if (usedTempRangedAmmo)
                inventoryStore.remove(ammoPtr, 1);
        }
    }
}

void MechanicsHelper::processCast(Cast cast, const MWWorld::Ptr& caster)
{
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Processing cast from %s of type %i, spellId %s, itemId %s, pressed %s, success %s",
        std::string(caster.getClass().getName(caster)).c_str(), cast.type, cast.spellId.c_str(), cast.itemId.c_str(),
        cast.pressed ? "true" : "false", cast.success ? "true" : "false");

    LOG_APPEND(TimedLog::LOG_VERBOSE, "- pressed: %s", cast.pressed ? "true" : "false");

    if (!cast.pressed)
    {
        LOG_APPEND(TimedLog::LOG_VERBOSE, "- success: %s", cast.success ? "true" : "false");
    }

    MWBase::Environment::get().getMechanicsManager()->setAttackingOrSpell(caster, cast.pressed);
    MWMechanics::CreatureStats &casterStats = caster.getClass().getCreatureStats(caster);

    MWWorld::Ptr victim;

    if (cast.target.isPlayer)
    {
        if (cast.target.guid == mwmp::Main::get().getLocalPlayer()->guid)
            victim = MWMechanics::getPlayer();
        else if (PlayerList::getPlayer(cast.target.guid) != nullptr)
            victim = PlayerList::getPlayer(cast.target.guid)->getPtr();
    }
    else
    {
        auto controller = mwmp::Main::get().getCellController();
        if (controller->isLocalActor(cast.target.refNum, cast.target.mpNum))
            victim = controller->getLocalActor(cast.target.refNum, cast.target.mpNum)->getPtr();
        else if (controller->isDedicatedActor(cast.target.refNum, cast.target.mpNum))
            victim = controller->getDedicatedActor(cast.target.refNum, cast.target.mpNum)->getPtr();
    }

    if (!cast.pressed)
        LOG_APPEND(TimedLog::LOG_INFO, "- target: %s", victim.isEmpty() ? "none" : victim.getCellRef().getRefId().toDebugString().c_str());

    if (cast.type == cast.REGULAR)
    {
        casterStats.getSpells().setSelectedSpell(ESM::RefId::stringRefId(cast.spellId));

        if (cast.success)
        {
            /*
                coop 0.52 : en 0.52, getHitContact ne cherche une cible que parmi les cibles de combat d'IA du
                lanceur ; un joueur distant n'en a pas, donc le sort rejoue ici ne touchait jamais personne
                (0.8.1 acceptait n'importe quelle cible dans ce cas). Le lanceur envoie maintenant sa cible :
                l'utiliser quand elle est connue ici, sinon garder la recherche normale (sorts sur soi, a distance).
            */
            const ESM::Spell* spell = MWBase::Environment::get().getESMStore()->get<ESM::Spell>().search(
                ESM::RefId::stringRefId(cast.spellId));
            if (spell != nullptr && !victim.isEmpty() && victim != caster)
            {
                MWMechanics::CastSpell castSpell(caster, victim, false, false);
                castSpell.mHitPosition = victim.getRefData().getPosition().asVec3();
                castSpell.cast(spell);
            }
            else
                MWBase::Environment::get().getWorld()->castSpell(caster);
        }

        LOG_APPEND(TimedLog::LOG_VERBOSE, "- spellId: %s", cast.spellId.c_str());
    }
    else if (cast.type == cast.ITEM)
    {
        casterStats.getSpells().setSelectedSpell(ESM::RefId{});

        MWWorld::InventoryStore& inventoryStore = caster.getClass().getInventoryStore(caster);

        MWWorld::ContainerStoreIterator it = inventoryStore.begin();
        for (; it != inventoryStore.end(); ++it)
        {
            if (Misc::StringUtils::ciEqual(MechanicsHelper::netId(it->getCellRef().getRefId()), cast.itemId))
                break;
        }

        // Add the item if it's missing
        if (it == inventoryStore.end())
            it = caster.getClass().getContainerStore(caster).add(ESM::RefId::stringRefId(cast.itemId), 1);

        inventoryStore.setSelectedEnchantItem(it);
        LOG_APPEND(TimedLog::LOG_VERBOSE, "- itemId: %s", cast.itemId.c_str());
        MWBase::Environment::get().getWorld()->castSpell(caster);
        inventoryStore.setSelectedEnchantItem(inventoryStore.end());
    }
}

bool MechanicsHelper::isStackingSpell(const std::string& id)
{
    return !MWBase::Environment::get().getWorld()->getStore().get<ESM::Spell>().search(ESM::RefId::stringRefId(id));
}

bool MechanicsHelper::doesEffectListContainEffect(const ESM::EffectList& effectList, short effectId, short attributeId, short skillId)
{
    const ESM::RefId effectRefId = ESM::MagicEffect::indexToRefId(effectId);
    const ESM::RefId attrRefId = (attributeId >= 0) ? ESM::Attribute::indexToRefId(attributeId) : ESM::RefId{};
    const ESM::RefId skillRefId = (skillId >= 0) ? ESM::Skill::indexToRefId(skillId) : ESM::RefId{};
    for (const auto &effect : effectList.mList)
    {
        if (effect.mData.mEffectID == effectRefId)
        {
            if (attributeId == -1 || effect.mData.mAttribute == attrRefId)
            {
                if (skillId == -1 || effect.mData.mSkill == skillRefId)
                {
                    return true;
                }
            }
        }
    }

    return false;
}

void MechanicsHelper::unequipItemsByEffect(const MWWorld::Ptr& ptr, short enchantmentType, const ESM::RefId& effectId, short attributeId, short skillId)
{
    MWBase::World *world = MWBase::Environment::get().getWorld();
    MWWorld::InventoryStore &ptrInventory = ptr.getClass().getInventoryStore(ptr);
    const int effectIdx = ESM::MagicEffect::refIdToIndex(effectId);
    if (effectIdx < 0) return;
    unequipItemsByEffect(ptr, enchantmentType, static_cast<short>(effectIdx), attributeId, skillId);
}

void MechanicsHelper::unequipItemsByEffect(const MWWorld::Ptr& ptr, short enchantmentType, short effectId, short attributeId, short skillId)
{
    MWBase::World *world = MWBase::Environment::get().getWorld();
    MWWorld::InventoryStore &ptrInventory = ptr.getClass().getInventoryStore(ptr);

    for (int slot = 0; slot < MWWorld::InventoryStore::Slots; slot++)
    {
        if (ptrInventory.getSlot(slot) != ptrInventory.end())
        {
            MWWorld::ConstContainerStoreIterator itemIterator = ptrInventory.getSlot(slot);
            ESM::RefId enchantmentId = itemIterator->getClass().getEnchantment(*itemIterator);

            if (!enchantmentId.empty())
            {
                const ESM::Enchantment* enchantment = world->getStore().get<ESM::Enchantment>().find(enchantmentId);

                if (enchantment->mData.mType == enchantmentType && doesEffectListContainEffect(enchantment->mEffects, effectId, attributeId, skillId))
                    ptrInventory.unequipSlot(slot);
            }
        }
    }
}

MWWorld::Ptr MechanicsHelper::getItemPtrFromStore(const mwmp::Item& item, MWWorld::ContainerStore& store)
{
    MWWorld::Ptr closestPtr;

    for (auto storeIterator = store.begin(); storeIterator != store.end(); ++storeIterator)
    {
        // Enchantment charges are often in the process of refilling themselves, so don't check for them here
        if (Misc::StringUtils::ciEqual(item.refId, MechanicsHelper::netId(storeIterator->getCellRef().getRefId())) &&
            item.count == storeIterator->getCellRef().getCount() &&
            item.charge == storeIterator->getCellRef().getCharge() &&
            Misc::StringUtils::ciEqual(item.soul, MechanicsHelper::netId(storeIterator->getCellRef().getSoul())))
        {
            // If we have no closestPtr, set it to the Ptr corresponding to this storeIterator; otherwise, make
            // sure the storeIterator's enchantmentCharge is closer to our goal than that of the previous closestPtr
            if (closestPtr.isEmpty() || abs(storeIterator->getCellRef().getEnchantmentCharge() - item.enchantmentCharge) <
                abs(closestPtr.getCellRef().getEnchantmentCharge() - item.enchantmentCharge))
            {
                closestPtr = *storeIterator;
            }
        }
    }

    return closestPtr;
}

bool MechanicsHelper::isCopy(const MWWorld::Ptr& actor)
{
    return mwmp::Main::get().getCellController()->isDedicatedActor(actor);
}

void MechanicsHelper::onCopyCellChange(const MWWorld::Ptr& actor, MWWorld::CellStore* cell)
{
    mwmp::CellController* cellController = mwmp::Main::get().getCellController();
    if (cellController->isDedicatedActor(actor))
        cellController->getDedicatedActor(actor)->cell = cell->getCell()->getEsm3();
}

// T77 (P133): nothing of the previous server kept after the return to the server browser (pending scripted
// transforms would be sent for the object with the same RefNum in the next world)
void MechanicsHelper::resetCoopState()
{
    sPendingTransforms.clear();
    sSentActiveSpellStamps.clear();
    sStopCombatLastSent.clear();
}
