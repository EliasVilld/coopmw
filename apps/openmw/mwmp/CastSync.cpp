#include <components/misc/rng.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/Utils.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/creaturestats.hpp"
#include "../mwmechanics/spellcasting.hpp"
#include "../mwmechanics/spellutil.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/inventorystore.hpp"

#include "ActorSync.hpp"
#include "CastSync.hpp"
#include "CellController.hpp"
#include "DedicatedActor.hpp"
#include "DedicatedPlayer.hpp"
#include "LocalActor.hpp"
#include "LocalPlayer.hpp"
#include "Main.hpp"
#include "NetId.hpp"
#include "PlayerRegistry.hpp"

using namespace mwmp;

Cast *mwmp::CastSync::getLocalCast(const MWWorld::Ptr& ptr)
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

void mwmp::CastSync::prepareScriptedCastRelease(const MWWorld::Ptr& caster, const MWWorld::Ptr& target)
{
    if (!caster.getClass().isActor())
        return;

    Cast* localCast = getLocalCast(caster);
    if (localCast == nullptr)
        return;

    localCast->success = true;
    localCast->pressed = false;
    localCast->shouldSend = true;
    localCast->target = ActorSync::getTarget(target);
}

Cast *mwmp::CastSync::getDedicatedCast(const MWWorld::Ptr& ptr)
{
    if (mwmp::PlayerRegistry::isDedicatedPlayer(ptr))
        return &mwmp::PlayerRegistry::getPlayer(ptr)->cast;
    else if (mwmp::Main::get().getCellController()->isDedicatedActor(ptr))
    {
        auto* a = mwmp::Main::get().getCellController()->getDedicatedActor(ptr);
        if (a) return &a->cast;
        else LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "getDedicatedCast: getDedicatedActor nullptr for %s", ptr.getCellRef().getRefId().toDebugString().c_str());
    }
    return nullptr;
}

bool mwmp::CastSync::isCopy(const MWWorld::Ptr& caster)
{
    return !caster.isEmpty() && (PlayerRegistry::isDedicatedPlayer(caster) || ActorSync::isCopy(caster));
}

void mwmp::CastSync::resetCast(Cast* cast)
{
    cast->isHit = false;
    cast->success = false;
    cast->target.isPlayer = false;
    cast->target.guid = RakNet::RakNetGUID();
    cast->target.refId.clear();
    cast->target.refNum = 0;
    cast->target.mpNum = 0;
}

bool mwmp::CastSync::getSpellSuccess(std::string spellId, const MWWorld::Ptr& caster)
{
    return Misc::Rng::roll0to99() < MWMechanics::getSpellSuccessChance(ESM::RefId::stringRefId(spellId), caster, nullptr, true, false);
}

void mwmp::CastSync::processCast(Cast cast, const MWWorld::Ptr& caster)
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
        else if (PlayerRegistry::getPlayer(cast.target.guid) != nullptr)
            victim = PlayerRegistry::getPlayer(cast.target.guid)->getPtr();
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
                In 0.52 getHitContact only looks for a target among the caster's AI combat targets; a remote
                player has none, so the spell replayed here never touched anyone (0.8.1 accepted any target in
                that case). The caster now sends its target: use it when it is known here, otherwise keep the
                normal search (spells on self, at range).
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
            if (Misc::StringUtils::ciEqual(mwmp::netId(it->getCellRef().getRefId()), cast.itemId))
                break;
        }

        // Add the item if it's missing
        if (it == inventoryStore.end())
            it = caster.getClass().getContainerStore(caster).add(ESM::RefId::stringRefId(cast.itemId), 1);

        inventoryStore.setSelectedEnchantItem(it);
        LOG_APPEND(TimedLog::LOG_VERBOSE, "- itemId: %s", cast.itemId.c_str());
        // The target sent by the caster, as for a spell above
        if (!victim.isEmpty() && victim != caster)
        {
            MWMechanics::CastSpell castSpell(caster, victim, false, false);
            castSpell.mHitPosition = victim.getRefData().getPosition().asVec3();
            castSpell.cast(*it);
        }
        else
            MWBase::Environment::get().getWorld()->castSpell(caster);
        inventoryStore.setSelectedEnchantItem(inventoryStore.end());
    }
}
