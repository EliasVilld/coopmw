#include <algorithm>

#include <components/esm3/loaddial.hpp>
#include <components/settings/values.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/openmw-mp/TimedLog.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/soundmanager.hpp"
#include "../mwbase/windowmanager.hpp"

#include "../mwdialogue/dialoguemanagerimp.hpp"

#include "../mwmechanics/aiactivate.hpp"
#include "../mwmechanics/aicombat.hpp"
#include "../mwmechanics/aiescort.hpp"
#include "../mwmechanics/aifollow.hpp"
#include "../mwmechanics/aitravel.hpp"
#include "../mwmechanics/aiwander.hpp"

#include "../mwmechanics/creaturestats.hpp"
#include "../mwmechanics/greetingstate.hpp"
#include "../mwmechanics/mechanicsmanagerimp.hpp"
#include "../mwmechanics/movement.hpp"

#include "../mwrender/animation.hpp"

#include "../mwworld/action.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/inventorystore.hpp"
#include "../mwworld/worldimp.hpp"
#include "../mwworld/worldmodel.hpp"

#include "DedicatedActor.hpp"
#include "Main.hpp"
#include "CellController.hpp"
#include "ActiveSpellSync.hpp"
#include "ActorSync.hpp"
#include "AiSync.hpp"
#include "NetId.hpp"
#include <components/vfs/pathutil.hpp>

using namespace mwmp;

namespace
{
    // Voice of the topic "hello" (the greeting of an NPC the player comes close to)
    bool isGreetingVoice(const std::string& sound)
    {
        const ESM::Dialogue* hello
            = MWBase::Environment::get().getESMStore()->get<ESM::Dialogue>().search(ESM::RefId::stringRefId("hello"));
        return hello != nullptr && std::any_of(hello->mInfo.begin(), hello->mInfo.end(), [&](const ESM::DialInfo& info) {
            return Misc::StringUtils::ciEqual(sound, info.mSound);
        });
    }
}

DedicatedActor::DedicatedActor()
{
    drawState = static_cast<char>(MWMechanics::DrawState::Nothing);
    movementFlags = 0;
    animation.groupname = "";
    sound = "";

    hasPositionData = false;
    hasStatsDynamicData = false;
    hasReceivedInitialEquipment = false;
    hasChangedCell = true;

    attack.pressed = false;
    cast.pressed = false;
}

DedicatedActor::~DedicatedActor()
{

}

void DedicatedActor::update(float dt)
{
    updateAttackHold(dt);

    // Only move and set anim flags if the framerate isn't too low
    if (dt < 0.1)
    {
        move(dt);
        setAnimFlags();
    }

    setStatsDynamic();
}

// The copy's own AiCombat no longer writes its attack flag (aicombat.cpp); the received press drives it alone.
// A press is applied at once, but its release waits until the copy has started the wind up (it may still be ending
// the follow of its previous attack) and held it as long as the authority did, so the attack is neither skipped nor
// shortened, and the strength (hence the follow animation) matches the authority's
void DedicatedActor::receiveAttackPress()
{
    if (attack.pressed)
    {
        attackHold = AttackHold::Pressed;
        attackHoldTime = 0.f;
        attackHeldFor = 0.f;
        attackWindUpTime = 0.f;
        attackWindUpStarted = false;
        attackInstant = false;
        setAttacking(true);
    }
    else if (attackHold == AttackHold::Pressed)
    {
        attackHold = AttackHold::Released;
        attackHeldFor = attackInstant ? 0.f : attackHoldTime;
    }
}

DedicatedActor::AttackHoldStats DedicatedActor::attackHoldStats;

void DedicatedActor::onAttackWindUp(bool instant)
{
    if (attackHold == AttackHold::None || attackWindUpStarted)
        return;

    attackHoldStats.windUps++;
    attackHoldStats.maxDelay = std::max(attackHoldStats.maxDelay, attackHoldTime);
    if (attackHoldTime > 0.25f)
        attackHoldStats.late++;

    attackWindUpStarted = true;
    attackWindUpTime = 0.f;
    attackInstant = instant;
    if (instant)
        attackHeldFor = 0.f;
}

void DedicatedActor::updateAttackHold(float dt)
{
    if (attackHold == AttackHold::None)
        return;

    attackHoldTime += dt;
    if (attackWindUpStarted)
        attackWindUpTime += dt;

    // Released on the frame closest to the authority's hold (the frames of both clients do not line up)
    const bool release
        = attackHold == AttackHold::Released && attackWindUpStarted && attackWindUpTime + dt / 2 >= attackHeldFor;
    // The copy never got ready to attack (knocked down, hit...), or the release packet was lost: drop the press
    const bool expired = (!attackWindUpStarted && attackHoldTime > 2.f) || attackHoldTime > 6.f;

    if (release || expired)
    {
        if (expired && !attackWindUpStarted)
            attackHoldStats.dropped++;
        if (expired)
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Dropping attack press of %s held %.2f s (wind up %s)",
                ptr.getCellRef().getRefId().toDebugString().c_str(), attackHoldTime,
                attackWindUpStarted ? "started" : "not started");
        attackHold = AttackHold::None;
        setAttacking(false);
    }
}

void DedicatedActor::setAttacking(bool attacking)
{
    if (!ptr.isEmpty())
        MWBase::Environment::get().getMechanicsManager()->setAttackingOrSpell(ptr, attacking);
}

void DedicatedActor::setCell(MWWorld::CellStore *cellStore)
{
    MWBase::World *world = MWBase::Environment::get().getWorld();

    ptr = world->moveObject(ptr, cellStore, osg::Vec3f(position.pos[0], position.pos[1], position.pos[2]));
    setMovementSettings();

    hasChangedCell = true;
}

void DedicatedActor::move(float dt)
{
    ESM::Position refPos = ptr.getRefData().getPosition();
    MWBase::World *world = MWBase::Environment::get().getWorld();
    const int maxInterpolationDistance = 40;

    // Apply interpolation only if the position hasn't changed too much from last time
    bool shouldInterpolate = abs(position.pos[0] - refPos.pos[0]) < maxInterpolationDistance && abs(position.pos[1] - refPos.pos[1]) < maxInterpolationDistance && abs(position.pos[2] - refPos.pos[2]) < maxInterpolationDistance;

    // Don't apply linear interpolation if the DedicatedActor has just gone through a cell change, because
    // the interpolated position will be invalid, causing a slight hopping glitch
    if (shouldInterpolate && !hasChangedCell)
    {
        static const int timeMultiplier = 15;
        osg::Vec3f lerp = ActorSync::getLinearInterpolation(refPos.asVec3(), position.asVec3(), dt * timeMultiplier);
        refPos.pos[0] = lerp.x();
        refPos.pos[1] = lerp.y();
        refPos.pos[2] = lerp.z();

        world->moveObject(ptr, osg::Vec3f(refPos.pos[0], refPos.pos[1], refPos.pos[2]));
    }
    else
    {
        setPosition();
        hasChangedCell = false;
    }

    setMovementSettings();
    world->rotateObject(ptr, osg::Vec3f(position.rot[0], position.rot[1], position.rot[2]));
}

void DedicatedActor::setMovementSettings()
{
    MWMechanics::Movement *move = &ptr.getClass().getMovementSettings(ptr);
    move->mPosition[0] = direction.pos[0];
    move->mPosition[1] = direction.pos[1];
    move->mPosition[2] = direction.pos[2];

    // Make sure the values are valid, or we'll get an infinite error loop
    if (!isnan(direction.rot[0]) && !isnan(direction.rot[1]) && !isnan(direction.rot[2]))
    {
        move->mRotation[0] = direction.rot[0];
        move->mRotation[1] = direction.rot[1];
        move->mRotation[2] = direction.rot[2];
    }
}

void DedicatedActor::setPosition()
{
    MWBase::World *world = MWBase::Environment::get().getWorld();
    world->moveObject(ptr, osg::Vec3f(position.pos[0], position.pos[1], position.pos[2]));
}

void DedicatedActor::setAnimFlags()
{
    using namespace MWMechanics;

    MWMechanics::CreatureStats *ptrCreatureStats = &ptr.getClass().getCreatureStats(ptr);

    ptrCreatureStats->setDrawState(static_cast<MWMechanics::DrawState>(drawState));

    ptrCreatureStats->setMovementFlag(CreatureStats::Flag_Run, (movementFlags & CreatureStats::Flag_Run) != 0);
    ptrCreatureStats->setMovementFlag(CreatureStats::Flag_Sneak, (movementFlags & CreatureStats::Flag_Sneak) != 0);
    ptrCreatureStats->setMovementFlag(CreatureStats::Flag_ForceJump, (movementFlags & CreatureStats::Flag_ForceJump) != 0);
    ptrCreatureStats->setMovementFlag(CreatureStats::Flag_ForceMoveJump, (movementFlags & CreatureStats::Flag_ForceMoveJump) != 0);
}

void DedicatedActor::setStatsDynamic()
{
    // Only set dynamic stats if we have received at least one packet about them
    if (!hasStatsDynamicData) return;

    MWMechanics::CreatureStats *ptrCreatureStats = &ptr.getClass().getCreatureStats(ptr);
    MWMechanics::DynamicStat<float> value;

    // Resurrect this Actor if it's not supposed to be dead according to its authority
    if (creatureStats.mDynamic[0].mCurrent > 0)
        MWBase::Environment::get().getMechanicsManager()->resurrect(ptr);

    for (int i = 0; i < 3; ++i)
    {
        value.readState(creatureStats.mDynamic[i]);
        ptrCreatureStats->setDynamic(i, value);
    }
}

void DedicatedActor::setEquipment()
{
    if (!ptr.getClass().hasInventoryStore(ptr))
        return;

    hasUnknownEquipment = false;

    MWWorld::InventoryStore& invStore = ptr.getClass().getInventoryStore(ptr);

    for (int slot = 0; slot < MWWorld::InventoryStore::Slots; ++slot)
    {
        int count = equipmentItems[slot].count;

        // If we've somehow received a corrupted item with a count lower than 0, ignore it
        if (count < 0) continue;

        MWWorld::ContainerStoreIterator it = invStore.getSlot(slot);

        const std::string &packetRefId = equipmentItems[slot].refId;
        int packetCharge = equipmentItems[slot].charge;
        std::string storeRefId = "";
        bool equal = false;

        if (it != invStore.end())
        {
            storeRefId = netId(it->getCellRef().getRefId());

            if (!Misc::StringUtils::ciEqual(storeRefId, packetRefId)) // if other item equiped
                invStore.unequipSlot(slot);
            else
                equal = true;
        }

        if (packetRefId.empty() || equal)
            continue;

        // The records made by the server may come after the equipment: the other slots must not wait for them
        if (MWBase::Environment::get().getESMStore()->find(ESM::RefId::stringRefId(packetRefId)) == 0)
        {
            LOG_APPEND(TimedLog::LOG_VERBOSE, "- Unknown equipment %s of %s", packetRefId.c_str(), refId.c_str());
            hasUnknownEquipment = true;
            continue;
        }

        if (findItem(packetRefId, packetCharge).isEmpty())
        {
            ptr.getClass().getContainerStore(ptr).add(ESM::RefId::stringRefId(packetRefId), count);
        }

        // Equip items silently if this is the first time equipment is being set for this character
        equipItem(packetRefId, packetCharge, !hasReceivedInitialEquipment);
    }

    hasReceivedInitialEquipment = true;
}

void DedicatedActor::retryEquipment()
{
    if (!hasUnknownEquipment)
        return;

    hasReceivedInitialEquipment = false; // silently
    setEquipment();
}

void DedicatedActor::setAi()
{
    MWMechanics::CreatureStats *ptrCreatureStats = &ptr.getClass().getCreatureStats(ptr);

    LOG_APPEND(TimedLog::LOG_VERBOSE, "- actor cellRef: %s %i-%i",
        ptr.getCellRef().getRefId().toDebugString().c_str(), ptr.getCellRef().getMpRefNum(), ptr.getCellRef().getMpNum());

    if (aiAction == mwmp::BaseActorList::CANCEL)
    {
        LOG_APPEND(TimedLog::LOG_VERBOSE, "-- Cancelling AI sequence");

        ptrCreatureStats->getAiSequence().clear();
    }
    else if (aiAction == mwmp::BaseActorList::TRAVEL)
    {
        LOG_APPEND(TimedLog::LOG_VERBOSE, "-- Travelling to %f, %f, %f",
            aiCoordinates.pos[0], aiCoordinates.pos[1], aiCoordinates.pos[2]);

        MWMechanics::AiTravel package(aiCoordinates.pos[0], aiCoordinates.pos[1], aiCoordinates.pos[2], false);
        ptrCreatureStats->getAiSequence().stack(package, ptr, true);
    }
    else if (aiAction == mwmp::BaseActorList::WANDER)
    {
        LOG_APPEND(TimedLog::LOG_VERBOSE, "-- Wandering for distance %i and duration %i, repetition is %s",
            aiDistance, aiDuration, aiShouldRepeat ? "true" : "false");

        std::vector<unsigned char> idleList;

        MWMechanics::AiWander package(aiDistance, aiDuration, -1, idleList, aiShouldRepeat);
        ptrCreatureStats->getAiSequence().stack(package, ptr, true);
    }
    else if (aiAction == mwmp::BaseActorList::COMBAT && !hasAiTarget)
    {
        // "Combat without a target": end of combat asked by a script on another player's client
        LOG_APPEND(TimedLog::LOG_VERBOSE, "-- Stopping combat");
        MWBase::Environment::get().getMechanicsManager()->stopCombat(ptr);
    }
    else if (aiAction == mwmp::BaseActorList::FOLLOW && !hasAiTarget)
    {
        LOG_APPEND(TimedLog::LOG_VERBOSE, "-- No longer following");
        AiSync::stopFollowing(ptr);
    }
    else if (aiAction == mwmp::BaseActorList::ESCORT && !hasAiTarget)
    {
        LOG_APPEND(TimedLog::LOG_VERBOSE, "-- No longer escorting");
        AiSync::stopEscorting(ptr);
    }
    else if (hasAiTarget)
    {
        MWWorld::Ptr targetPtr;

        if (aiTarget.isPlayer)
        {
            targetPtr = ActorSync::getPlayerPtr(aiTarget);

            LOG_APPEND(TimedLog::LOG_VERBOSE, "-- Has player target %s", targetPtr.isEmpty() ? "unknown here"
                : std::string(targetPtr.getClass().getName(targetPtr)).c_str());
        }
        else
        {
            if (mwmp::Main::get().getCellController()->isLocalActor(aiTarget.refNum, aiTarget.mpNum))
            {
                auto* la = mwmp::Main::get().getCellController()->getLocalActor(aiTarget.refNum, aiTarget.mpNum);
                if (la) targetPtr = la->getPtr();
                else LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "DedicatedActor::setAi: getLocalActor returned nullptr for %i-%i", aiTarget.refNum, aiTarget.mpNum);
            }
            else if (mwmp::Main::get().getCellController()->isDedicatedActor(aiTarget.refNum, aiTarget.mpNum))
            {
                auto* da = mwmp::Main::get().getCellController()->getDedicatedActor(aiTarget.refNum, aiTarget.mpNum);
                if (da) targetPtr = da->getPtr();
                else LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "DedicatedActor::setAi: getDedicatedActor returned nullptr for %i-%i", aiTarget.refNum, aiTarget.mpNum);
            }
            else if (aiAction == mwmp::BaseActorList::ACTIVATE)
                targetPtr = MWBase::Environment::get().getWorld()->searchPtrViaUniqueIndex(aiTarget.refNum, aiTarget.mpNum);

            if (!targetPtr.isEmpty())
            {
                LOG_APPEND(TimedLog::LOG_VERBOSE, "-- Has actor target %s %i-%i",
                    targetPtr.getCellRef().getRefId().toDebugString().c_str(), aiTarget.refNum, aiTarget.mpNum);
            }
            else
            {
                LOG_APPEND(TimedLog::LOG_VERBOSE, "-- Has invalid actor target %i-%i",
                    aiTarget.refNum, aiTarget.mpNum);
            }

        }

        if (!targetPtr.isEmpty())
        {
            if (aiAction == mwmp::BaseActorList::ACTIVATE)
            {
                LOG_APPEND(TimedLog::LOG_VERBOSE, "-- Activating target");

                MWMechanics::AiActivate package(targetPtr);
                ptrCreatureStats->getAiSequence().stack(package, ptr, true);
            }

            if (aiAction == mwmp::BaseActorList::COMBAT)
            {
                LOG_APPEND(TimedLog::LOG_VERBOSE, "-- Starting combat with target");

                // A fight already known here can be received again when the actor changes authority
                if (!ptrCreatureStats->getAiSequence().isInCombat(targetPtr))
                {
                    MWMechanics::AiCombat package(targetPtr);
                    ptrCreatureStats->getAiSequence().stack(package, ptr, true);
                }
            }
            else if (aiAction == mwmp::BaseActorList::ESCORT)
            {
                LOG_APPEND(TimedLog::LOG_VERBOSE, "-- Being escorted by target, for duration %i, to coordinates %f, %f, %f",
                    aiDuration, aiCoordinates.pos[0], aiCoordinates.pos[1], aiCoordinates.pos[2]);

                // Already known here when the actor changes cell or authority, or when the script of each client asks for it
                if (!AiSync::isEscorting(ptr, aiCoordinates.asVec3()))
                {
                    // The package finds its target by its reference number: make sure it has one
                    MWBase::Environment::get().getWorldModel()->registerPtr(targetPtr);
                    MWMechanics::AiEscort package(targetPtr.getCellRef().getRefNum(), std::string_view{},
                        static_cast<int>(aiDuration), aiCoordinates.pos[0], aiCoordinates.pos[1], aiCoordinates.pos[2], false);
                    ptrCreatureStats->getAiSequence().stack(package, ptr, true);
                }
            }
            else if (aiAction == mwmp::BaseActorList::FOLLOW)
            {
                LOG_APPEND(TimedLog::LOG_VERBOSE, "-- Following target");

                // Already known here when the actor changes cell or authority
                if (!AiSync::isFollowing(ptr, targetPtr))
                {
                    MWMechanics::AiFollow package(targetPtr);
                    package.allowAnyDistance(true);
                    ptrCreatureStats->getAiSequence().stack(package, ptr, true);
                }
            }
        }
    }
}

void DedicatedActor::playAnimation()
{
    if (!animation.groupname.empty())
    {
        MWBase::Environment::get().getMechanicsManager()->playAnimationGroup(ptr,
            animation.groupname, animation.mode, animation.count, animation.persist);

        animation.groupname.clear();
    }
}

void DedicatedActor::playSound()
{
    if (!sound.empty())
    {
        // The copy runs its own greeting to the local player: the greeting of its authority to another player, relayed
        // a moment later, would cut it and be heard as a second one. Any other voice (cry of a hit, attack) is played
        if (MWBase::Environment::get().getSoundManager()->sayActive(ptr)
            && MWBase::Environment::get().getMechanicsManager()->getGreetingState(ptr) == MWMechanics::GreetingState::InProgress
            && isGreetingVoice(sound))
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_VERBOSE, "Actor %s greets the local player, %s not played", refId.c_str(), sound.c_str());
            sound.clear();
            return;
        }
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Actor %s says %s", refId.c_str(), sound.c_str());
        MWBase::Environment::get().getSoundManager()->say(ptr, Misc::ResourceHelpers::correctSoundPath(VFS::Path::Normalized(sound))); // say() no longer adds "sound/" (as OpCommand Say)

        MWBase::WindowManager *winMgr = MWBase::Environment::get().getWindowManager();
        ESM::RefId caption = MWBase::Environment::get().getDialogueManager()->getVoiceCaption(ESM::RefId::stringRefId(sound));
        if (!caption.empty() && Settings::gui().mSubtitles)
            winMgr->messageBox(caption.getRefIdString(), MWGui::ShowInDialogueMode_Never);

        sound.clear();
    }
}

MWWorld::Ptr DedicatedActor::findItem(const std::string& itemId, int charge)
{
    MWWorld::Ptr found;

    for (const auto &itemPtr : ptr.getClass().getInventoryStore(ptr))
    {
        if (!::Misc::StringUtils::ciEqual(netId(itemPtr.getCellRef().getRefId()), itemId))
            continue;

        if (itemPtr.getCellRef().getCharge() == charge)
            return itemPtr;
        if (found.isEmpty())
            found = itemPtr;
    }

    return found;
}

void DedicatedActor::equipItem(std::string itemId, int charge, bool noSound)
{
    const MWWorld::Ptr itemPtr = findItem(itemId, charge);
    if (itemPtr.isEmpty())
        return;

    std::shared_ptr<MWWorld::Action> action = itemPtr.getClass().use(itemPtr);
    action->execute(ptr, noSound);
}

void DedicatedActor::addSpellsActive()
{
    // No createSpellGfx (see DedicatedPlayer::addSpellsActive): ActiveSpells handles the VFX
    for (const auto& activeSpell : spellsActiveChanges.activeSpells)
        ActiveSpellSync::addReceived(getPtr(), activeSpell);
}

void DedicatedActor::removeSpellsActive()
{
    // Stacking spells: the instance named by its timestamp
    for (const auto& activeSpell : spellsActiveChanges.activeSpells)
        ActiveSpellSync::removeReceived(getPtr(), activeSpell, false);
}

void DedicatedActor::setSpellsActive()
{
    MWMechanics::ActiveSpells& activeSpells = getPtr().getClass().getCreatureStats(getPtr()).getActiveSpells();
    activeSpells.clear(getPtr());

    // Proceed by adding spells active
    addSpellsActive();
}

MWWorld::Ptr DedicatedActor::getPtr()
{
    return ptr;
}

void DedicatedActor::setPtr(const MWWorld::Ptr& newPtr)
{
    ptr = newPtr;

    refId = netId(ptr.getCellRef().getRefId());
    refNum = ptr.getCellRef().getMpRefNum();
    mpNum = ptr.getCellRef().getMpNum();

    position = ptr.getRefData().getPosition();
    drawState = static_cast<char>(ptr.getClass().getCreatureStats(ptr).getDrawState());

    // The received press drives the copy's attack flag alone: drop the flag left by the actor's former controller
    // (an authority that left the cell in the middle of an attack), or the copy winds up on its own before any press,
    // that wind up is not counted, and every later press is held forever without being released
    setAttacking(false);
}

void DedicatedActor::reloadPtr()
{
    MWBase::World* world = MWBase::Environment::get().getWorld();
    world->disable(ptr);
    world->enable(ptr);
}
