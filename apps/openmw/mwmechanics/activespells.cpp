#include "activespells.hpp"

#include <components/debug/debuglog.hpp>

#include <components/misc/resourcehelpers.hpp>

#include <components/misc/strings/algorithm.hpp>

#include <components/esm/generatedrefid.hpp>
#include <components/esm3/actoridconverter.hpp>
#include <components/esm3/loadench.hpp>
#include <components/esm3/loadmgef.hpp>
#include <components/esm3/loadstat.hpp>

#include <components/settings/values.hpp>

#include "actorutil.hpp"
#include "creaturestats.hpp"
#include "spellcasting.hpp"
#include "spelleffects.hpp"

/*
    Start of tes3mp addition

    Include additional headers for multiplayer purposes
*/
#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/creaturestats.hpp"
#include "../mwworld/class.hpp"
#include "../mwmp/Main.hpp"
#include "../mwmp/LocalPlayer.hpp"
#include "../mwmp/CellController.hpp"
#include "../mwmp/LocalActor.hpp"
#include "../mwmp/MechanicsHelper.hpp"
/* End of tes3mp addition */

#include "../mwbase/environment.hpp"
#include "../mwbase/luamanager.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwbase/world.hpp"

#include "../mwrender/animation.hpp"

#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/inventorystore.hpp"
#include "../mwworld/worldmodel.hpp"

namespace
{
    bool merge(std::vector<ESM::ActiveEffect>& present, const std::vector<ESM::ActiveEffect>& queued)
    {
        // Can't merge if we already have an effect with the same effect index
        auto problem = std::find_if(queued.begin(), queued.end(), [&](const auto& qEffect) {
            return std::find_if(present.begin(), present.end(), [&](const auto& pEffect) {
                return pEffect.mEffectIndex == qEffect.mEffectIndex;
            }) != present.end();
        });
        if (problem != queued.end())
            return false;
        present.insert(present.end(), queued.begin(), queued.end());
        return true;
    }

    void addEffects(
        std::vector<ESM::ActiveEffect>& effects, const ESM::EffectList& list, bool ignoreResistances = false)
    {
        for (const auto& enam : list.mList)
        {
            if (enam.mData.mRange != ESM::RT_Self)
                continue;
            ESM::ActiveEffect effect;
            effect.mEffectId = enam.mData.mEffectID;
            effect.mArg = MWMechanics::EffectKey(enam.mData).mArg;
            effect.mMagnitude = 0.f;
            effect.mMinMagnitude = static_cast<float>(enam.mData.mMagnMin);
            effect.mMaxMagnitude = static_cast<float>(enam.mData.mMagnMax);
            effect.mEffectIndex = static_cast<int32_t>(enam.mIndex);
            effect.mFlags = ESM::ActiveEffect::Flag_None;
            if (ignoreResistances)
                effect.mFlags |= ESM::ActiveEffect::Flag_Ignore_Resistances;
            effect.mDuration = -1;
            effect.mTimeLeft = -1;
            effects.emplace_back(effect);
        }
    }
}

namespace MWMechanics
{
    struct ActiveSpells::UpdateContext
    {
        bool mUpdatedEnemy = false;
        bool mUpdatedHitOverlay = false;
        bool mUpdateSpellWindow = false;
        bool mPlayNonLooping = false;
        bool mEraseRemoved = false;
        bool mUpdate;

        UpdateContext(bool update)
            : mUpdate(update)
        {
        }
    };

    ActiveSpells::IterationGuard::IterationGuard(ActiveSpells& spells)
        : mActiveSpells(spells)
    {
        mActiveSpells.mIterating = true;
    }

    ActiveSpells::IterationGuard::~IterationGuard()
    {
        mActiveSpells.mIterating = false;
    }

    ActiveSpells::ActiveSpellParams::ActiveSpellParams(
        const MWWorld::Ptr& caster, const ESM::RefId& id, std::string_view sourceName, ESM::RefNum item)
        : mSourceSpellId(id)
        , mDisplayName(sourceName)
        , mItem(item)
        , mFlags()
        , mWorsenings(-1)
    {
        if (!caster.isEmpty() && caster.getClass().isActor())
            mCaster = caster.getCellRef().getRefNum();
    }

    ActiveSpells::ActiveSpellParams::ActiveSpellParams(
        const ESM::Spell* spell, const MWWorld::Ptr& actor, bool ignoreResistances)
        : mSourceSpellId(spell->mId)
        , mDisplayName(spell->mName)
        , mCaster(actor.getCellRef().getRefNum())
        , mFlags()
        , mWorsenings(-1)
    {
        assert(spell->mData.mType != ESM::Spell::ST_Spell && spell->mData.mType != ESM::Spell::ST_Power);
        setFlag(ESM::ActiveSpells::Flag_SpellStore);
        if (spell->mData.mType == ESM::Spell::ST_Ability)
            setFlag(ESM::ActiveSpells::Flag_AffectsBaseValues);
        addEffects(mEffects, spell->mEffects, ignoreResistances);
    }

    ActiveSpells::ActiveSpellParams::ActiveSpellParams(
        const MWWorld::ConstPtr& item, const ESM::Enchantment* enchantment, const MWWorld::Ptr& actor)
        : mSourceSpellId(item.getCellRef().getRefId())
        , mDisplayName(item.getClass().getName(item))
        , mCaster(actor.getCellRef().getRefNum())
        , mItem(item.getCellRef().getRefNum())
        , mFlags()
        , mWorsenings(-1)
    {
        assert(enchantment->mData.mType == ESM::Enchantment::ConstantEffect);
        addEffects(mEffects, enchantment->mEffects);
        setFlag(ESM::ActiveSpells::Flag_Equipment);
    }

    ActiveSpells::ActiveSpellParams::ActiveSpellParams(const ESM::ActiveSpells::ActiveSpellParams& params)
        : mActiveSpellId(params.mActiveSpellId)
        , mSourceSpellId(params.mSourceSpellId)
        , mEffects(params.mEffects)
        , mDisplayName(params.mDisplayName)
        , mCaster(params.mCaster)
        , mItem(params.mItem)
        , mFlags(params.mFlags)
        , mWorsenings(params.mWorsenings)
        , mNextWorsening({ params.mNextWorsening })
    {
    }

    ActiveSpells::ActiveSpellParams::ActiveSpellParams(const ActiveSpellParams& params, const MWWorld::Ptr& actor)
        : mSourceSpellId(params.mSourceSpellId)
        , mDisplayName(params.mDisplayName)
        , mCaster(actor.getCellRef().getRefNum())
        , mItem(params.mItem)
        , mFlags(params.mFlags)
        , mWorsenings(-1)
    {
    }

    ESM::ActiveSpells::ActiveSpellParams ActiveSpells::ActiveSpellParams::toEsm() const
    {
        ESM::ActiveSpells::ActiveSpellParams params;
        params.mActiveSpellId = mActiveSpellId;
        params.mSourceSpellId = mSourceSpellId;
        params.mEffects = mEffects;
        params.mDisplayName = mDisplayName;
        params.mCaster = mCaster;
        params.mItem = mItem;
        params.mFlags = mFlags;
        params.mWorsenings = mWorsenings;
        params.mNextWorsening = mNextWorsening.toEsm();
        return params;
    }

    void ActiveSpells::ActiveSpellParams::setFlag(ESM::ActiveSpells::Flags flag)
    {
        mFlags = static_cast<ESM::ActiveSpells::Flags>(mFlags | flag);
    }

    void ActiveSpells::ActiveSpellParams::worsen()
    {
        ++mWorsenings;
        if (!mWorsenings)
            mNextWorsening = MWBase::Environment::get().getWorld()->getTimeStamp();
        mNextWorsening += CorprusStats::sWorseningPeriod;
    }

    bool ActiveSpells::ActiveSpellParams::shouldWorsen() const
    {
        return mWorsenings >= 0 && MWBase::Environment::get().getWorld()->getTimeStamp() >= mNextWorsening;
    }

    void ActiveSpells::ActiveSpellParams::resetWorsenings()
    {
        mWorsenings = -1;
    }

    ESM::RefId ActiveSpells::ActiveSpellParams::getEnchantment() const
    {
        // Enchantment id is not stored directly. Instead the enchanted item is stored.
        const auto& store = MWBase::Environment::get().getESMStore();
        switch (store->find(mSourceSpellId))
        {
            case ESM::REC_ARMO:
                return store->get<ESM::Armor>().find(mSourceSpellId)->mEnchant;
            case ESM::REC_BOOK:
                return store->get<ESM::Book>().find(mSourceSpellId)->mEnchant;
            case ESM::REC_CLOT:
                return store->get<ESM::Clothing>().find(mSourceSpellId)->mEnchant;
            case ESM::REC_WEAP:
                return store->get<ESM::Weapon>().find(mSourceSpellId)->mEnchant;
            default:
                return {};
        }
    }

    const ESM::Spell* ActiveSpells::ActiveSpellParams::getSpell() const
    {
        return MWBase::Environment::get().getESMStore()->get<ESM::Spell>().search(getSourceSpellId());
    }

    bool ActiveSpells::ActiveSpellParams::hasFlag(ESM::ActiveSpells::Flags flags) const
    {
        return static_cast<ESM::ActiveSpells::Flags>(mFlags & flags) == flags;
    }

    void ActiveSpells::update(const MWWorld::Ptr& ptr, float duration)
    {
        if (mIterating)
            return;
        auto& creatureStats = ptr.getClass().getCreatureStats(ptr);
        assert(&creatureStats.getActiveSpells() == this);
        IterationGuard guard{ *this };
        // Erase no longer active spells and effects
        for (auto spellIt = mSpells.begin(); spellIt != mSpells.end();)
        {
            if (spellIt->hasFlag(ESM::ActiveSpells::Flag_SpellStore))
            {
                const ESM::Spell* spell
                    = MWBase::Environment::get().getESMStore()->get<ESM::Spell>().search(spellIt->mSourceSpellId);
                if (spell && ptr.getClass().getCreatureStats(ptr).getSpells().hasSpell(spell))
                    ++spellIt;
                else
                {
                    if (spell == nullptr)
                        Log(Debug::Error) << "Dropping non-existent active effect: " << spellIt->mSourceSpellId;
                    auto params = *spellIt;
                    spellIt = mSpells.erase(spellIt);
                    for (const auto& effect : params.mEffects)
                        onMagicEffectRemoved(ptr, params, effect);
                    applyPurges(ptr, &spellIt);
                }
                continue;
            }
            else if (!spellIt->hasFlag(ESM::ActiveSpells::Flag_Temporary))
            {
                ++spellIt;
                continue;
            }
            bool removedSpell = false;
            for (auto effectIt = spellIt->mEffects.begin(); effectIt != spellIt->mEffects.end();)
            {
                if (effectIt->mFlags & ESM::ActiveEffect::Flag_Remove && effectIt->mTimeLeft <= 0.f)
                {
                    auto effect = *effectIt;
                    effectIt = spellIt->mEffects.erase(effectIt);
                    // tes3mp addition (coop 0.52) : retrait envoye une seule fois, quand le sort n'a plus d'effet (et non
                    // a chaque effet : chez les autres, le retrait supprime tout le sort). Lu avant applyPurges.
                    const bool spellEnded = spellIt->mEffects.empty();
                    const ESM::RefId endedSpellId = spellIt->getSourceSpellId();
                    const ESM::RefId endedActiveSpellId = spellIt->getActiveSpellId();
                    onMagicEffectRemoved(ptr, *spellIt, effect);
                    removedSpell = applyPurges(ptr, &spellIt, &effectIt);
                    if (spellEnded)
                        MechanicsHelper::sendSpellsActiveRemoval(ptr, endedSpellId, endedActiveSpellId);
                    if (removedSpell)
                        break;
                }
                else
                {
                    ++effectIt;
                }
            }
            if (removedSpell)
                continue;
            if (spellIt->mEffects.empty())
                spellIt = mSpells.erase(spellIt);
            else
                ++spellIt;
        }

        UpdateContext context(duration > 0.f);
        /*
            Start of tes3mp change (major)

            (coop 0.52, d'apres 0.8.1) Whenever the local player or a local actor gains an active spell as a
            result of gameplay, send it to the server. Spells received from the server are added without sending
        */
        auto* cellController = mwmp::Main::get().getCellController();
        const bool isLocalPlayer = ptr == getPlayer();
        const bool isLocalActor = !isLocalPlayer && cellController->isLocalActor(ptr);
        for (const auto& queued : mQueue)
        {
            ActiveSpellParams spell = queued;
            // (coop 0.52, P8) effets nuisibles d'un autre joueur ecartes si le serveur interdit ce PvP
            if (isLocalPlayer && !MechanicsHelper::removePvpBlockedEffects(ptr, spell))
                continue;
            const std::size_t before = mSpells.size();
            addToSpells(ptr, spell, context);
            if ((isLocalPlayer || isLocalActor) && mSpells.size() > before)
            {
                const ActiveSpellParams& added = mSpells.back();
                const ESM::RefId& sourceId = added.getSourceSpellId();
                const std::string id = sourceId.is<ESM::StringRefId>() || sourceId.empty() ? sourceId.getRefIdString()
                                                                                           : sourceId.serializeText();
                const bool stacking = added.hasFlag(ESM::ActiveSpells::Flag_Stackable);
                if (isLocalPlayer)
                    mwmp::Main::get().getLocalPlayer()->sendSpellsActiveAddition(id, stacking, added);
                else if (auto* localActor = cellController->getLocalActor(ptr))
                    localActor->sendSpellsActiveAddition(id, stacking, added);
            }
        }
        mQueue.clear();
        for (const auto& spell : mNetworkQueue)
            addToSpells(ptr, spell, context);
        mNetworkQueue.clear();
        /* End of tes3mp change (major) */

        if (!creatureStats.isDead())
        {
            // Vanilla only does this on cell change I think
            const auto& spells = creatureStats.getSpells();
            for (const ESM::Spell* spell : spells)
            {
                if (spell->mData.mType != ESM::Spell::ST_Spell && spell->mData.mType != ESM::Spell::ST_Power
                    && !isSpellActive(spell->mId))
                {
                    initParams(ptr, ActiveSpellParams{ spell, ptr, true }, context);
                }
            }
        }

        if (ptr.getClass().hasInventoryStore(ptr)
            && !(creatureStats.isDead() && creatureStats.isDeathAnimationFinished()))
        {
            auto& store = ptr.getClass().getInventoryStore(ptr);
            if (store.getInvListener() != nullptr)
            {
                context.mPlayNonLooping = !store.isFirstEquip();
                const auto world = MWBase::Environment::get().getWorld();
                for (int slotIndex = 0; slotIndex < MWWorld::InventoryStore::Slots; slotIndex++)
                {
                    auto slot = store.getSlot(slotIndex);
                    if (slot == store.end())
                        continue;
                    const ESM::RefId& enchantmentId = slot->getClass().getEnchantment(*slot);
                    if (enchantmentId.empty())
                        continue;
                    const ESM::Enchantment* enchantment
                        = world->getStore().get<ESM::Enchantment>().search(enchantmentId);
                    if (enchantment == nullptr || enchantment->mData.mType != ESM::Enchantment::ConstantEffect)
                        continue;
                    if (std::find_if(mSpells.begin(), mSpells.end(),
                            [&](const ActiveSpellParams& params) {
                                return params.mItem == slot->getCellRef().getRefNum()
                                    && params.hasFlag(ESM::ActiveSpells::Flag_Equipment)
                                    && params.mSourceSpellId == slot->getCellRef().getRefId();
                            })
                        != mSpells.end())
                        continue;
                    // world->breakInvisibility leads to a stack overflow as it calls this method so just break
                    // invisibility manually
                    purgeEffect(ptr, ESM::MagicEffect::Invisibility);
                    applyPurges(ptr);
                    const bool added = initParams(ptr, ActiveSpellParams{ *slot, enchantment, ptr }, context);
                    if (added)
                        context.mUpdateSpellWindow = true;
                }
            }
        }

        const MWWorld::Ptr player = MWMechanics::getPlayer();
        // Update effects
        context.mEraseRemoved = true;
        for (auto spellIt = mSpells.begin(); spellIt != mSpells.end();)
        {
            updateActiveSpell(ptr, duration, spellIt, context);
        }

        if (Settings::game().mClassicCalmSpellsBehavior)
        {
            ESM::RefId effect
                = ptr.getClass().isNpc() ? ESM::MagicEffect::CalmHumanoid : ESM::MagicEffect::CalmCreature;
            if (creatureStats.getMagicEffects().getOrDefault(effect).getMagnitude() > 0.f)
                creatureStats.getAiSequence().stopCombat();
        }

        if (ptr == player && context.mUpdateSpellWindow)
        {
            // Something happened with the spell list -- possibly while the game is paused,
            // so we want to make the spell window get the memo.
            // We don't normally want to do this, so this targets constant enchantments.
            MWBase::Environment::get().getWindowManager()->updateSpellWindow();
        }
    }

    bool ActiveSpells::updateActiveSpell(
        const MWWorld::Ptr& ptr, float duration, Collection::iterator& spellIt, UpdateContext& context)
    {
        const auto caster = MWBase::Environment::get().getWorldModel()->getPtr(spellIt->mCaster);
        bool removedSpell = false;
        std::vector<int> reflectedEffects;
        for (auto it = spellIt->mEffects.begin(); it != spellIt->mEffects.end();)
        {
            if (it->mFlags & ESM::ActiveEffect::Flag_Remove && it->mTimeLeft <= 0.f
                && spellIt->hasFlag(ESM::ActiveSpells::Flag_Temporary))
            {
                ++it;
                continue;
            }
            auto result = applyMagicEffect(ptr, caster, *spellIt, *it, duration, context.mPlayNonLooping);
            if (result.mType == MagicApplicationResult::Type::REFLECTED)
            {
                reflectedEffects.push_back(it->mEffectIndex);
                it = spellIt->mEffects.erase(it);
            }
            else if (result.mType == MagicApplicationResult::Type::REMOVED)
                it = spellIt->mEffects.erase(it);
            else
            {
                const MWWorld::Ptr player = MWMechanics::getPlayer();
                ++it;
                if (!context.mUpdatedEnemy && result.mShowHealth && caster == player && ptr != player)
                {
                    MWBase::Environment::get().getWindowManager()->setEnemy(ptr);
                    context.mUpdatedEnemy = true;
                }
                if (!context.mUpdatedHitOverlay && result.mShowHit && ptr == player)
                {
                    MWBase::Environment::get().getWindowManager()->activateHitOverlay(false);
                    context.mUpdatedHitOverlay = true;
                }
            }
            removedSpell = applyPurges(ptr, &spellIt, &it);
            if (removedSpell)
                break;
        }
        if (!reflectedEffects.empty())
        {
            const ESM::Static* reflectStatic = MWBase::Environment::get().getESMStore()->get<ESM::Static>().find(
                ESM::RefId::stringRefId("VFX_Reflect"));
            MWRender::Animation* animation = MWBase::Environment::get().getWorld()->getAnimation(ptr);
            if (animation && !reflectStatic->mModel.empty())
            {
                const VFS::Path::Normalized reflectStaticModel
                    = Misc::ResourceHelpers::correctMeshPath(reflectStatic->mModel.getNormalized());
                animation->addEffect(reflectStaticModel, ESM::MagicEffect::Reflect.getValue(), false);
            }
            auto reflectCaster = Settings::game().mClassicReflectedAbsorbSpellsBehavior ? caster : ptr;
            MWBase::Environment::get().getLuaManager()->applyMagicEffects(spellIt->mSourceSpellId, reflectCaster,
                spellIt->mItem, caster, reflectedEffects, true, true, false, true);
        }
        if (removedSpell)
            return true;

        if (context.mEraseRemoved)
        {
            bool remove = false;
            if (spellIt->hasFlag(ESM::ActiveSpells::Flag_Equipment))
            {
                // Remove effects tied to equipment that has been unequipped
                const auto& store = ptr.getClass().getInventoryStore(ptr);
                remove = true;
                for (int slotIndex = 0; slotIndex < MWWorld::InventoryStore::Slots; slotIndex++)
                {
                    auto slot = store.getSlot(slotIndex);
                    if (slot != store.end() && slot->getCellRef().getRefNum().isSet()
                        && slot->getCellRef().getRefNum() == spellIt->mItem)
                    {
                        remove = false;
                        break;
                    }
                }
            }
            if (remove)
            {
                auto params = *spellIt;
                spellIt = mSpells.erase(spellIt);
                for (const auto& effect : params.mEffects)
                    onMagicEffectRemoved(ptr, params, effect);
                applyPurges(ptr, &spellIt);
                context.mUpdateSpellWindow = true;
                return true;
            }
        }
        ++spellIt;
        return false;
    }

    bool ActiveSpells::initParams(const MWWorld::Ptr& ptr, const ActiveSpellParams& params, UpdateContext& context)
    {
        mSpells.emplace_back(params);
        if (mSpells.back().getActiveSpellId().empty())
            mSpells.back().setActiveSpellId(MWBase::Environment::get().getESMStore()->generateId());
        auto it = mSpells.end();
        --it;
        // We instantly apply the effect with a duration of 0 so continuous effects can be purged before truly applying
        if (context.mUpdate && updateActiveSpell(ptr, 0.f, it, context))
            return false;
        return true;
    }

    void ActiveSpells::addToSpells(const MWWorld::Ptr& ptr, const ActiveSpellParams& spell, UpdateContext& context)
    {
        if (!spell.hasFlag(ESM::ActiveSpells::Flag_Stackable))
        {
            auto found = std::find_if(mSpells.begin(), mSpells.end(), [&](const auto& existing) {
                return spell.mSourceSpellId == existing.mSourceSpellId && spell.mCaster == existing.mCaster
                    && spell.mItem == existing.mItem;
            });
            if (found != mSpells.end())
            {
                if (!spell.hasFlag(ESM::ActiveSpells::Flag_Temporary))
                    return;
                if (merge(found->mEffects, spell.mEffects))
                    return;
                for (auto& effect : found->mEffects)
                    effect.mTimeLeft = 0.f;
            }
        }
        initParams(ptr, spell, context);
    }

    ActiveSpells::ActiveSpells()
        : mIterating(false)
    {
    }

    ActiveSpells::TIterator ActiveSpells::begin() const
    {
        return mSpells.begin();
    }

    ActiveSpells::TIterator ActiveSpells::end() const
    {
        return mSpells.end();
    }

    ActiveSpells::TIterator ActiveSpells::getActiveSpellById(const ESM::RefId& id)
    {
        for (TIterator it = begin(); it != end(); it++)
            if (it->getActiveSpellId() == id)
                return it;
        return end();
    }

    bool ActiveSpells::isSpellActive(const ESM::RefId& id) const
    {
        return std::find_if(mSpells.begin(), mSpells.end(), [&](const auto& spell) {
            return spell.mSourceSpellId == id;
        }) != mSpells.end();
    }

    /*
        Start of tes3mp addition
    */
    bool ActiveSpells::linkSummonedCreature(const ESM::RefId& effectId, ESM::RefNum creature)
    {
        for (auto& spell : mSpells)
        {
            for (auto& effect : spell.mEffects)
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
    /* End of tes3mp addition */

    bool ActiveSpells::isEnchantmentActive(const ESM::RefId& id) const
    {
        const auto& store = MWBase::Environment::get().getESMStore();
        if (store->get<ESM::Enchantment>().search(id) == nullptr)
            return false;

        return std::find_if(mSpells.begin(), mSpells.end(), [&](const auto& spell) {
            return spell.getEnchantment() == id;
        }) != mSpells.end();
    }

    void ActiveSpells::addSpell(const ActiveSpellParams& params)
    {
        mQueue.emplace_back(params);
    }

    /* Start of tes3mp addition */
    void ActiveSpells::addSpell(const ESM::RefId& id, bool stack, std::vector<ActiveEffect> effects,
                                const std::string& displayName, const MWWorld::Ptr& caster, int timestampDay, double timestampHour,
                                bool restored)
    {
        ESM::ActiveSpells::ActiveSpellParams esmParams;
        esmParams.mSourceSpellId = id;
        // coop 0.52 : identifiant unique de la copie, prefixe par le jeton de l'emetteur (horodatage de l'ajout) pour
        // que son retrait vise cette instance. Une instance restauree par le serveur (SET : connexion, reconnexion)
        // porte un jeton que le serveur 0.8.1 ne conserve pas : elle est marquee "~" (voir removeSpellByNetworkStamp)
        static unsigned int copyCounter = 0;
        esmParams.mActiveSpellId = ESM::RefId::stringRefId(
            MechanicsHelper::networkActiveSpellId(id.getRefIdString(), timestampDay, timestampHour).getRefIdString()
            + (restored ? "~#" : "#") + std::to_string(++copyCounter));
        esmParams.mEffects = std::move(effects);
        esmParams.mDisplayName = displayName;
        // tes3mp addition (coop 0.52, P101): keep the caster, so absorb effects credit it and caster-linked effects end with it
        if (!caster.isEmpty())
            esmParams.mCaster = caster.getCellRef().getRefNum();
        // coop 0.52 : effet recu du serveur (sort, potion, ingredient, objet...). Temporaire : il prend fin avec sa
        // duree ou avec le paquet de retrait ; Flag_SpellStore le faisait rejeter s'il ne venait pas du livre de sorts
        esmParams.mFlags = stack ? static_cast<ESM::ActiveSpells::Flags>(
                               ESM::ActiveSpells::Flag_Temporary | ESM::ActiveSpells::Flag_Stackable)
                                 : ESM::ActiveSpells::Flag_Temporary;
        mNetworkQueue.emplace_back(ActiveSpellParams{ esmParams });   // coop 0.52 : recu du serveur, pas de renvoi
    }
    /* End of tes3mp addition */

    void ActiveSpells::addSpell(const ESM::Spell* spell, const MWWorld::Ptr& actor, bool ignoreResistances)
    {
        mQueue.emplace_back(ActiveSpellParams{ spell, actor, ignoreResistances });
    }

    void ActiveSpells::purge(ParamsPredicate predicate, const MWWorld::Ptr& ptr)
    {
        assert(&ptr.getClass().getCreatureStats(ptr).getActiveSpells() == this);
        mPurges.emplace(predicate);
        if (!mIterating)
        {
            IterationGuard guard{ *this };
            applyPurges(ptr);
        }
    }

    void ActiveSpells::purge(EffectPredicate predicate, const MWWorld::Ptr& ptr)
    {
        assert(&ptr.getClass().getCreatureStats(ptr).getActiveSpells() == this);
        mPurges.emplace(predicate);
        if (!mIterating)
        {
            IterationGuard guard{ *this };
            applyPurges(ptr);
        }
    }

    bool ActiveSpells::applyPurges(const MWWorld::Ptr& ptr, std::list<ActiveSpellParams>::iterator* currentSpell,
        std::vector<ActiveEffect>::iterator* currentEffect)
    {
        bool removedCurrentSpell = false;
        while (!mPurges.empty())
        {
            auto predicate = mPurges.front();
            mPurges.pop();
            for (auto spellIt = mSpells.begin(); spellIt != mSpells.end();)
            {
                bool isCurrentSpell = currentSpell && *currentSpell == spellIt;
                std::visit(
                    [&](auto&& variant) {
                        using T = std::decay_t<decltype(variant)>;
                        if constexpr (std::is_same_v<T, ParamsPredicate>)
                        {
                            if (variant(*spellIt))
                            {
                                auto params = *spellIt;
                                spellIt = mSpells.erase(spellIt);
                                if (isCurrentSpell)
                                {
                                    *currentSpell = spellIt;
                                    removedCurrentSpell = true;
                                }
                                for (const auto& effect : params.mEffects)
                                    onMagicEffectRemoved(ptr, params, effect);
                                MechanicsHelper::sendSpellsActiveRemoval(
                                    ptr, params.getSourceSpellId(), params.getActiveSpellId()); // tes3mp addition (coop 0.52, P110)
                            }
                            else
                                ++spellIt;
                        }
                        else
                        {
                            static_assert(std::is_same_v<T, EffectPredicate>, "Non-exhaustive visitor");
                            for (auto effectIt = spellIt->mEffects.begin(); effectIt != spellIt->mEffects.end();)
                            {
                                if (variant(*spellIt, *effectIt))
                                {
                                    auto effect = *effectIt;
                                    if (isCurrentSpell && currentEffect)
                                    {
                                        auto distance = std::distance(spellIt->mEffects.begin(), *currentEffect);
                                        if (effectIt <= *currentEffect)
                                            distance--;
                                        effectIt = spellIt->mEffects.erase(effectIt);
                                        *currentEffect = spellIt->mEffects.begin() + distance;
                                    }
                                    else
                                        effectIt = spellIt->mEffects.erase(effectIt);
                                    onMagicEffectRemoved(ptr, *spellIt, effect);
                                    if (spellIt->mEffects.empty()) // tes3mp addition (coop 0.52, P110)
                                        MechanicsHelper::sendSpellsActiveRemoval(
                                            ptr, spellIt->getSourceSpellId(), spellIt->getActiveSpellId());
                                }
                                else
                                    ++effectIt;
                            }
                            ++spellIt;
                        }
                    },
                    predicate);
            }
        }
        return removedCurrentSpell;
    }

    void ActiveSpells::removeEffectsBySourceSpellId(const MWWorld::Ptr& ptr, const ESM::RefId& id)
    {
        purge([=](const ActiveSpellParams& params) { return params.mSourceSpellId == id; }, ptr);
    }

    void ActiveSpells::removeEffectsByActiveSpellId(const MWWorld::Ptr& ptr, const ESM::RefId& id)
    {
        purge([=](const ActiveSpellParams& params) { return params.mActiveSpellId == id; }, ptr);
    }

    void ActiveSpells::purgeEffect(const MWWorld::Ptr& ptr, ESM::RefId effectId, ESM::RefId effectArg)
    {
        purge(
            [=](const ActiveSpellParams&, const ESM::ActiveEffect& effect) {
                if (!(effect.mFlags & ESM::ActiveEffect::Flag_Applied))
                    return false;
                if (effectArg.empty())
                    return effect.mEffectId == effectId;
                return effect.mEffectId == effectId && effect.getSkillOrAttribute() == effectArg;
            },
            ptr);
    }

    void ActiveSpells::purge(const MWWorld::Ptr& ptr, ESM::RefNum actor)
    {
        purge([=](const ActiveSpellParams& params) { return params.mCaster == actor; }, ptr);
    }

    void ActiveSpells::clear(const MWWorld::Ptr& ptr)
    {
        mQueue.clear();
        mNetworkQueue.clear();
        MechanicsHelper::SpellsActiveRemovalMute mute; // tes3mp addition (coop 0.52, P132): no removal sent by clear()
        purge([](const ActiveSpellParams& params) { return true; }, ptr);
    }

    void ActiveSpells::skipWorsenings(double hours)
    {
        for (auto& spell : mSpells)
        {
            if (spell.mWorsenings >= 0)
                spell.mNextWorsening += hours;
        }
    }

    /* Start of tes3mp addition */
    bool ActiveSpells::removeSpellByNetworkStamp(
        const MWWorld::Ptr& ptr, const ESM::RefId& id, int timestampDay, double timestampHour)
    {
        // coop 0.52 : retrait de l'instance que designe le jeton de l'emetteur. Si elle a deja expire ici (meme duree
        // des deux cotes), ne rien faire plutot que retirer une autre instance a sa place. Retrait par purge, pour que
        // chaque effet soit annule et son visuel retire (onMagicEffectRemoved)
        const std::string base
            = MechanicsHelper::networkActiveSpellId(id.getRefIdString(), timestampDay, timestampHour).getRefIdString();
        const ActiveSpellParams* restoredCandidate = nullptr;
        float restoredTimeLeft = 0.f;
        for (const ActiveSpellParams& spell : mSpells)
        {
            // Copies recues ont un identifiant texte ; les sorts propres a l'acteur (race, signe) un identifiant
            // genere, que getRefIdString refuse (exception : retrait abandonne et image interrompue, P55)
            if (!spell.mActiveSpellId.is<ESM::StringRefId>())
                continue;
            const std::string& copyId = spell.mActiveSpellId.getRefIdString();
            if (copyId.rfind(base + "#", 0) == 0)
            {
                // Live instance: its token is unique, this is the one
                removeEffectsByActiveSpellId(ptr, spell.mActiveSpellId);
                return true;
            }
            if (copyId.rfind(base + "~#", 0) == 0)
            {
                // Restored instance: the token is not reliable (several may share it). Only the one about to end can be
                // the instance that just ended at the sender, which only sends removals on expiry
                float timeLeft = 0.f;
                for (const ActiveEffect& effect : spell.mEffects)
                    timeLeft = std::max(timeLeft, effect.mTimeLeft);
                if (restoredCandidate == nullptr || timeLeft < restoredTimeLeft)
                {
                    restoredCandidate = &spell;
                    restoredTimeLeft = timeLeft;
                }
            }
        }
        if (restoredCandidate == nullptr || restoredTimeLeft > 2.f)
            return false;
        removeEffectsByActiveSpellId(ptr, ESM::RefId(restoredCandidate->mActiveSpellId));
        return true;
    }
    /* End of tes3mp addition */

    void ActiveSpells::writeState(ESM::ActiveSpells& state) const
    {
        for (const auto& spell : mSpells)
            state.mSpells.emplace_back(spell.toEsm());
        for (const auto& spell : mQueue)
            state.mQueue.emplace_back(spell.toEsm());
    }

    void ActiveSpells::readState(const ESM::ActiveSpells& state)
    {
        for (const ESM::ActiveSpells::ActiveSpellParams& spell : state.mSpells)
        {
            mSpells.emplace_back(ActiveSpellParams{ spell });
            // Generate ID for older saves that didn't have any.
            if (mSpells.back().getActiveSpellId().empty())
                mSpells.back().setActiveSpellId(MWBase::Environment::get().getESMStore()->generateId());
        }
        for (const ESM::ActiveSpells::ActiveSpellParams& spell : state.mQueue)
            mQueue.emplace_back(ActiveSpellParams{ spell });
        if (state.mActorIdConverter)
        {
            const auto convertSummons = [converter = state.mActorIdConverter](auto& collection) {
                for (ActiveSpellParams& params : collection)
                {
                    converter->convert(params.mCaster, params.mCaster.mIndex);
                    for (ESM::ActiveEffect& effect : params.mEffects)
                    {
                        if (ESM::RefNum* refNum = std::get_if<ESM::RefNum>(&effect.mArg))
                            converter->convert(*refNum, refNum->mIndex);
                    }
                }
            };
            convertSummons(mSpells);
            convertSummons(mQueue);
        }
    }

    void ActiveSpells::unloadActor(const MWWorld::Ptr& ptr)
    {
        purge([](const auto& spell) { return spell.hasFlag(ESM::ActiveSpells::Flag_Temporary); }, ptr);
        mQueue.clear();
        mNetworkQueue.clear();

    }

    /* Start of tes3mp addition */
    void ActiveSpells::purgeEffectByArg(const ESM::RefId& effectId, int effectArg)
    {
        const int idx = ESM::MagicEffect::refIdToIndex(effectId);
        if (idx >= 0)
            purgeEffectByArg(static_cast<short>(idx), effectArg);
    }
    /* End of tes3mp addition */

    /* Start of tes3mp addition */
    void ActiveSpells::purgeEffectByArg(short effectId, int effectArg)
    {
        const ESM::RefId effectRefId = ESM::MagicEffect::indexToRefId(effectId);
        const ESM::RefId argRefId = ESM::Attribute::indexToRefId(effectArg);
        for (auto& spell : mSpells)
        {
            for (auto effectIt = spell.mEffects.begin(); effectIt != spell.mEffects.end();)
            {
                bool argMatch = std::holds_alternative<ESM::RefId>(effectIt->mArg)
                    && std::get<ESM::RefId>(effectIt->mArg) == argRefId;
                if (effectIt->mEffectId == effectRefId && argMatch)
                    effectIt = spell.mEffects.erase(effectIt);
                else
                    ++effectIt;
            }
        }
    }

    float ActiveSpells::getEffectDuration(short effectId, ESM::RefId sourceId)
    {
        const ESM::RefId effectRefId = ESM::MagicEffect::indexToRefId(effectId);
        for (const auto& spell : mSpells)
        {
            if (spell.mSourceSpellId == sourceId)
            {
                for (const auto& effect : spell.mEffects)
                {
                    if (effect.mEffectId == effectRefId)
                        return effect.mDuration;
                }
            }
        }
        return 0.f;
    }
    /* End of tes3mp addition */
}
