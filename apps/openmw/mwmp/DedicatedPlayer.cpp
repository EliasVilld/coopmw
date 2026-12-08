#include <algorithm>
#include <cmath>

#include <components/settings/values.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <boost/algorithm/clamp.hpp>
#include <components/esm/attr.hpp>
#include <components/esm3/loadbsgn.hpp>
#include <components/esm3/loadrace.hpp>
#include <components/esm3/loadskil.hpp>
#include <components/esm3/loadspel.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/vfs/pathutil.hpp>
#include <apps/openmw/mwmechanics/steering.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/soundmanager.hpp"

#include "../mwclass/npc.hpp"

#include "../mwdialogue/dialoguemanagerimp.hpp"

#include "../mwgui/windowmanagerimp.hpp"

#include "../mwinput/inputmanagerimp.hpp"

#include "../mwmechanics/actor.hpp"
#include "../mwmechanics/aitravel.hpp"
#include "../mwmechanics/creaturestats.hpp"
#include "../mwmechanics/movement.hpp"
#include "../mwmechanics/npcstats.hpp"
#include "../mwmechanics/mechanicsmanagerimp.hpp"
#include "../mwmechanics/spellcasting.hpp"

#include "../mwstate/statemanagerimp.hpp"

#include "../mwworld/action.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/customdata.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/inventorystore.hpp"
#include "../mwworld/player.hpp"
#include "../mwworld/worldimp.hpp"

#include "DedicatedPlayer.hpp"
#include "Main.hpp"
#include "GuiController.hpp"
#include "CellController.hpp"
#include "ActiveSpellSync.hpp"
#include "ActorSync.hpp"
#include "NetId.hpp"
#include "RecordStore.hpp"


using namespace mwmp;

DedicatedPlayer::DedicatedPlayer(RakNet::RakNetGUID guid) : BasePlayer(guid)
{
    reference = 0;
    attack.pressed = false;
    cast.pressed = false;

    creatureStats.mDead = false;
    creatureStats.mLevel = 0; // not known yet
    // Give this new character a temporary high fatigue so it doesn't spawn on
    // the ground
    creatureStats.mDynamic[2].mBase = 1000;

    attack.instant = false;

    MWBase::World* world = MWBase::Environment::get().getWorld();
    
    // Initialize with a default cell; will be updated when the player's actual cell is received
    cell = ESM::Cell{};
    position.pos[0] = position.pos[1] = position.pos[2] = 0;

    npc = *world->getPlayerPtr().get<ESM::NPC>()->mBase;
    npc.mId = ESM::RefId{};
    previousRace = npc.mRace.getRefIdString();

    hasReceivedInitialEquipment = false;
    hasFinishedInitialTeleportation = false;

    isJumping = false;
    wasJumping = false;
}

DedicatedPlayer::~DedicatedPlayer()
{

}

void DedicatedPlayer::update(float dt)
{
    expireStatusSpells(dt);

    if (ptr.isEmpty())
        return;

    // The copy was not able to release the shot (bow not bent, knocked down...): drop it
    if (shotReleaseTime > 0.f && (shotReleaseTime -= dt) <= 0.f)
        onAttackRelease();

    // Only move and set anim flags if the framerate isn't too low
    if (dt < 0.1)
    {
        move(dt);
        setAnimFlags();
    }

    MWMechanics::CreatureStats *ptrCreatureStats = &ptr.getClass().getCreatureStats(ptr);

    MWMechanics::DynamicStat<float> value;

    if (creatureStats.mDead)
    {
        value.readState(creatureStats.mDynamic[0]);
        ptrCreatureStats->setHealth(value);
        return;
    }

    for (int i = 0; i < 3; ++i)
    {
        value.readState(creatureStats.mDynamic[i]);
        ptrCreatureStats->setDynamic(i, value);
    }

    if (ptrCreatureStats->isDead())
        MWBase::Environment::get().getMechanicsManager()->resurrect(ptr);

    ptrCreatureStats->setAttacked(false);

    // The abilities of the copy raise its base values, while the received values already include
    // them, so apply the received ones again once they have arrived
    if (creatureStats.mAttributes[ESM::Attribute::Speed].mBase > 0)
        setAttributes();
    if (npcStats.mSkills[ESM::Skill::Athletics].mBase > 0)
        setSkills();

    ptrCreatureStats->getAiSequence().stopCombat();

    ptrCreatureStats->setAlarmed(false);
    ptrCreatureStats->setAiSetting(MWMechanics::AiSetting::Alarm, 0);
    ptrCreatureStats->setAiSetting(MWMechanics::AiSetting::Fight, 0);
    ptrCreatureStats->setAiSetting(MWMechanics::AiSetting::Flee, 0);
    ptrCreatureStats->setAiSetting(MWMechanics::AiSetting::Hello, 0);
}

void DedicatedPlayer::receiveRangedAttack(const Attack& received)
{
    // The impact of a projectile says nothing about the next shot, which may already be bent
    if (received.isHit)
        return;

    rangedPressed = received.pressed;
    if (!received.pressed)
        shotReleaseTime = 0.5f;
    MWBase::Environment::get().getMechanicsManager()->setAttackingOrSpell(
        ptr, rangedPressed && shotReleaseTime <= 0.f);
}

void DedicatedPlayer::onAttackRelease()
{
    if (attack.type != Attack::RANGED)
        shotReleaseTime = 0.f;
    if (shotReleaseTime == 0.f)
        return;

    shotReleaseTime = 0.f;
    MWBase::Environment::get().getMechanicsManager()->setAttackingOrSpell(ptr, rangedPressed);
}

void DedicatedPlayer::move(float dt)
{
    if (!reference) return;

    ESM::Position refPos = ptr.getRefData().getPosition();
    MWBase::World *world = MWBase::Environment::get().getWorld();
    const int maxInterpolationDistance = 80;

    // Apply interpolation only if the position hasn't changed too much from last time
    bool shouldInterpolate =
            abs(position.pos[0] - refPos.pos[0]) < maxInterpolationDistance &&
            abs(position.pos[1] - refPos.pos[1]) < maxInterpolationDistance &&
            abs(position.pos[2] - refPos.pos[2]) < maxInterpolationDistance;

    if (shouldInterpolate)
    {
        static const int timeMultiplier = 15;
        osg::Vec3f lerp = ActorSync::getLinearInterpolation(refPos.asVec3(), position.asVec3(), dt * timeMultiplier);

        world->moveObject(ptr, osg::Vec3f(lerp.x(), lerp.y(), lerp.z()));
    }
    else
        world->moveObject(ptr, osg::Vec3f(position.pos[0], position.pos[1], position.pos[2]));

    world->rotateObject(ptr, osg::Vec3f(position.rot[0], 0, position.rot[2]));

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

void DedicatedPlayer::setBaseInfo()
{
    // Use the previous race if the new one doesn't exist
    if (!RecordStore::doesRecordIdExist<ESM::Race>(npc.mRace))
        npc.mRace = ESM::RefId::stringRefId(previousRace);

    // Npc starts as a copy of the local player's record, whose spell list holds the local abilities
    // and spells. Keep only the powers of the remote birthsign (race powers are added to the instance itself)
    npc.mSpells.mList.clear();
    if (const ESM::BirthSign* sign = MWBase::Environment::get().getESMStore()->get<ESM::BirthSign>().search(
            ESM::RefId::stringRefId(birthsign)))
        npc.mSpells.mList = sign->mPowers.mList;

    if (!reference)
    {
        npc.mId = RecordStore::createRecord(npc)->mId;
        createReference(npc.mId);
    }
    else
    {
        // The same look again (the base info comes more than once): no reload, which would drop the temporary
        // active spells of the reference (OpenMW removes them from an actor taken out of the scene)
        const ESM::NPC* current = MWBase::Environment::get().getESMStore()->get<ESM::NPC>().search(npc.mId);
        const bool sameLook = current != nullptr && current->mRace == npc.mRace && current->mHead == npc.mHead
            && current->mHair == npc.mHair && current->isMale() == npc.isMale() && current->mName == npc.mName;
        RecordStore::overrideRecord(npc);
        if (!sameLook)
            reloadPtr();
    }

    // Only set equipment if the player isn't disguised as a creature
    if (ptr.getType() == ESM::NPC::sRecordId)
    {
        setEquipment();

        // An existing reference keeps its own spells when its record changes (the birthsign arrives
        // in a later ID_PLAYER_BASEINFO than the first one), so rebuild them from the race and the record
        MWMechanics::Spells& spells = ptr.getClass().getCreatureStats(ptr).getSpells();
        spells.clear();
        spells.addAllToInstance(
            MWBase::Environment::get().getESMStore()->get<ESM::Race>().find(npc.mRace)->mPowers.mList);
        spells.addAllToInstance(npc.mSpells.mList);
    }

    previousRace = npc.mRace.getRefIdString();
}

void DedicatedPlayer::setClass()
{
    // Npc starts as a copy of the local player's record, so it carried the local player's class
    MWWorld::ESMStore& store = *MWBase::Environment::get().getESMStore();

    if (charClass.mId.empty() && charClass.mName.empty())
        return; // nothing chosen yet
    if (charClass.mId.empty()) // custom class: a local record holding it, like the class creation dialog makes
    {
        ESM::Class customClass = charClass;
        customClass.mData.mIsPlayable = 0x1;

        if (!customClassId.empty() && store.get<ESM::Class>().search(customClassId))
        {
            customClass.mId = customClassId;
            store.overrideRecord(customClass);
        }
        else
            customClassId = store.insert(customClass)->mId;

        npc.mClass = customClassId;
    }
    else if (store.get<ESM::Class>().search(charClass.mId))
        npc.mClass = charClass.mId;
    else
    {
        LOG_APPEND(TimedLog::LOG_INFO, "- Ignored invalid default class %s for %s",
            charClass.mId.toDebugString().c_str(), npc.mName.c_str());
        return;
    }

    LOG_APPEND(TimedLog::LOG_INFO, "- %s has class %s (%s)", npc.mName.c_str(), npc.mClass.toDebugString().c_str(),
        store.get<ESM::Class>().find(npc.mClass)->mName.c_str());

    // Before the first ID_PLAYER_BASEINFO there is no reference yet: it is made with this class
    if (reference)
        setBaseInfo();
}

void DedicatedPlayer::setStatsDynamic()
{
    if (ptr.isEmpty()) return;
    MWMechanics::CreatureStats* ptrCreatureStats = &getPtr().getClass().getCreatureStats(getPtr());
    MWMechanics::DynamicStat<float> value;

    for (int i = 0; i < 3; ++i)
    {
        value.readState(creatureStats.mDynamic[i]);
        ptrCreatureStats->setDynamic(i, value);
    }
}

void DedicatedPlayer::setAnimFlags()
{
    if (ptr.isEmpty()) return;
    using namespace MWMechanics;

    MWBase::World *world = MWBase::Environment::get().getWorld();

    // Until we figure out a better workaround for disabling player gravity,
    // simply cast Levitate over and over on a player that's supposed to be flying
    if (!isFlying && !hasTcl && !isLevitationPurged)
    {
        ptr.getClass().getCreatureStats(ptr).getActiveSpells().removeEffectsByActiveSpellId(ptr, ESM::RefId::stringRefId("Levitate"));
        isLevitationPurged = true;
    }
    else if ((isFlying || hasTcl) && !world->isFlying(ptr))
    {
        MWMechanics::CastSpell levitationCast(ptr, ptr);
        levitationCast.mHitPosition = ptr.getRefData().getPosition().asVec3();
        levitationCast.mAlwaysSucceed = true;
        levitationCast.cast(ESM::RefId::stringRefId("Levitate"));
        isLevitationPurged = false;
    }

    if (isJumping && !wasJumping)
    {
        world->setOnGround(ptr, false);
        wasJumping = true;
    }
    else if (wasJumping && !isJumping)
    {
        world->setOnGround(ptr, true);
        wasJumping = false;
    }

    MWMechanics::CreatureStats *ptrCreatureStats = &ptr.getClass().getCreatureStats(ptr);

    ptrCreatureStats->setDrawState(static_cast<MWMechanics::DrawState>(drawState));

    ptrCreatureStats->setMovementFlag(CreatureStats::Flag_Run, (movementFlags & CreatureStats::Flag_Run) != 0);
    ptrCreatureStats->setMovementFlag(CreatureStats::Flag_Sneak, (movementFlags & CreatureStats::Flag_Sneak) != 0);
    ptrCreatureStats->setMovementFlag(CreatureStats::Flag_ForceJump, (movementFlags & CreatureStats::Flag_ForceJump) != 0);
    ptrCreatureStats->setMovementFlag(CreatureStats::Flag_ForceMoveJump, (movementFlags & CreatureStats::Flag_ForceMoveJump) != 0);
}

void DedicatedPlayer::setAttributes()
{
    if (ptr.isEmpty()) return;
    MWMechanics::CreatureStats *ptrCreatureStats = &ptr.getClass().getCreatureStats(ptr);
    MWMechanics::AttributeValue attributeValue;

    for (int i = 0; i < 8; ++i)
    {
        const ESM::RefId attributeId = ESM::Attribute::indexToRefId(i);
        attributeValue.readState(creatureStats.mAttributes[attributeId]);
        ptrCreatureStats->setAttribute(attributeId, attributeValue);
    }
}

void DedicatedPlayer::setSkills()
{
    if (ptr.isEmpty()) return;
    // Go no further if the player is disguised as a creature
    if (ptr.getType() != ESM::NPC::sRecordId) return;

    MWMechanics::NpcStats *ptrNpcStats = &ptr.getClass().getNpcStats(ptr);
    MWMechanics::SkillValue skillValue;

    for (int i = 0; i < 27; ++i)
    {
        const ESM::RefId skillId = ESM::Skill::indexToRefId(i);
        skillValue.readState(npcStats.mSkills[skillId]);
        ptrNpcStats->setSkill(skillId, skillValue);
    }
}

void DedicatedPlayer::setEquipment()
{
    if (ptr.isEmpty()) return;
    // Go no further if the player is disguised as a creature
    if (!ptr.getClass().hasInventoryStore(ptr)) return;

    bool equippedSomething = false;
    hasUnknownEquipment = false;

    MWWorld::InventoryStore& invStore = ptr.getClass().getInventoryStore(ptr);
    for (int slot = 0; slot < MWWorld::InventoryStore::Slots; ++slot)
    {
        MWWorld::ContainerStoreIterator it = invStore.getSlot(slot);

        const std::string &packetRefId = equipmentItems[slot].refId;
        std::string ptrItemId = "";
        bool equal = false;

        if (it != invStore.end())
        {
            ptrItemId = netId(it->getCellRef().getRefId());

            if (!Misc::StringUtils::ciEqual(ptrItemId, packetRefId)) // if other item is now equipped
            {
                MWWorld::ContainerStore &store = ptr.getClass().getContainerStore(ptr);

                // Remove the items that are no longer equipped, except for throwing weapons and ranged weapon ammo that
                // have just run out but still need to be kept briefly so they can be used in attacks about to be released
                bool shouldRemove = true;

                if (attack.type == mwmp::Attack::RANGED && packetRefId.empty() && (!attack.pressed || shotReleaseTime > 0.f))
                {
                    if (slot == MWWorld::InventoryStore::Slot_CarriedRight && Misc::StringUtils::ciEqual(ptrItemId, attack.rangedWeaponId))
                        shouldRemove = false;
                    else if (slot == MWWorld::InventoryStore::Slot_Ammunition && Misc::StringUtils::ciEqual(ptrItemId, attack.rangedAmmoId))
                        shouldRemove = false;
                }
                
                if (shouldRemove)
                {
                    store.remove(ESM::RefId::stringRefId(ptrItemId), store.count(ESM::RefId::stringRefId(ptrItemId)));
                }
            }
            else
                equal = true;
        }

        if (packetRefId.empty() || equal)
            continue;

        // The records made by the server may come after the equipment: the other slots must not wait for them
        if (MWBase::Environment::get().getESMStore()->find(ESM::RefId::stringRefId(packetRefId)) == 0)
        {
            LOG_APPEND(TimedLog::LOG_VERBOSE, "- Unknown equipment %s of %s", packetRefId.c_str(), npc.mName.c_str());
            hasUnknownEquipment = true;
            continue;
        }

        const int count = equipmentItems[slot].count;
        ptr.getClass().getContainerStore(ptr).add(ESM::RefId::stringRefId(packetRefId), count);
        // Equip items silently if this is the first time equipment is being set for this character
        equipItem(packetRefId, !hasReceivedInitialEquipment);
        equippedSomething = true;
    }

    // Only track the initial equipment as received if at least one item has been equipped
    if (equippedSomething)
        hasReceivedInitialEquipment = true;
}

void DedicatedPlayer::retryEquipment()
{
    if (!hasUnknownEquipment)
        return;

    hasReceivedInitialEquipment = false; // silently
    setEquipment();
}

void DedicatedPlayer::setShapeshift()
{
    if (ptr.isEmpty() && !reference) return;
    MWBase::World* world = MWBase::Environment::get().getWorld();

    bool isNpc = false;

    if (reference)
        isNpc = !ptr.isEmpty() && ptr.getType() == ESM::NPC::sRecordId;

    if (creatureRefId != previousCreatureRefId || displayCreatureName != previousDisplayCreatureName)
    {
        if (!creatureRefId.empty() && RecordStore::doesRecordIdExist<ESM::Creature>(ESM::RefId::stringRefId(creatureRefId)))
        {
            deleteReference();

            const ESM::Creature* tmpCreature = world->getStore().get<ESM::Creature>().search(ESM::RefId::stringRefId(creatureRefId));
            creature = *tmpCreature;
            creature.mScript = ESM::RefId{};
            if (!displayCreatureName)
                creature.mName = npc.mName;
            LOG_APPEND(TimedLog::LOG_INFO, "- %s is disguised as %s", npc.mName.c_str(), creatureRefId.c_str());

            // Is this our first time creating a creature record id for this player? If so, keep it around
            // and reuse it
            if (creatureRecordId.empty())
            {
                creature.mId = RecordStore::createRecord(creature)->mId;
                creatureRecordId = creature.mId;
                LOG_APPEND(TimedLog::LOG_INFO, "- Creating new creature record %s", creatureRecordId.toDebugString().c_str());
            }
            else
            {
                creature.mId = creatureRecordId;
                RecordStore::overrideRecord(creature);
            }

            LOG_APPEND(TimedLog::LOG_INFO, "- Creating reference for %s", creature.mId.toDebugString().c_str());
            createReference(creature.mId);
        }
        // This player was already a creature, but the new creature refId was empty or
        // invalid, so we'll turn this player into their NPC self again as a result
        else if (!isNpc)
        {
            if (reference)
            {
                deleteReference();
            }

            RecordStore::overrideRecord(npc);
            createReference(npc.mId);
            reloadPtr();
        }

        previousCreatureRefId = creatureRefId;
        previousDisplayCreatureName = displayCreatureName;
    }

    if (!ptr.isEmpty() && ptr.getType() == ESM::NPC::sRecordId)
    {
        MWBase::Environment::get().getMechanicsManager()->setWerewolf(ptr, isWerewolf);

        if (!isWerewolf)
            setEquipment();
    }

    if (!ptr.isEmpty())
        MWBase::Environment::get().getWorld()->scaleObject(ptr, scale);
}

void DedicatedPlayer::setCell()
{
    // Prevent cell update when reference doesn't exist
    if (!reference) return;

    MWBase::World *world = MWBase::Environment::get().getWorld();

    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server says DedicatedPlayer %s moved to %s",
        npc.mName.c_str(), cell.getShortDescription().c_str());

    MWWorld::CellStore *cellStore = Main::get().getCellController()->getCellStore(cell);

    if (!cellStore)
    {
        LOG_APPEND(TimedLog::LOG_INFO, "%s", "- Cell doesn't exist on this client");
        world->disable(getPtr());
        return;
    }
    else
        world->enable(getPtr());

    // Make sure the Ptr's dynamic stats and anim flags are up-to-date, so it doesn't show up
    // knocked down or in a jump loop when it shouldn't
    setStatsDynamic();
    setAnimFlags();

    // Allow this player's reference to move across a cell now that a manual cell
    // update has been called
    setPtr(world->moveObject(ptr, cellStore, osg::Vec3f(position.pos[0], position.pos[1], position.pos[2])));

    // Remove the marker entirely if this player has moved to an interior that is inactive for us
    if (!cell.isExterior() && !Main::get().getCellController()->isActiveWorldCell(cell))
        removeMarker();
    // Otherwise, update their marker so the player shows up in the right cell on the world map
    else
    {
        enableMarker();
    }

    // If this player is now in a cell that we are the local authority over, we should send them all
    // NPC data in that cell
    if (Main::get().getCellController()->hasLocalAuthority(cell))
        Main::get().getCellController()->getCell(cell)->updateLocal(true);

    // If this player is a new player or is now in a region that we are the weather authority over,
    // or is a new player, we should send our latest weather data to the server
    if (world->getWeatherCreationState())
    {
        const ESM::Cell myCell = getPtr().getCell()->getCell()->getEsm3();
        const ESM::Cell playerCell = world->getPlayerPtr().getCell()->getCell()->getEsm3();
        if (!hasFinishedInitialTeleportation || Misc::StringUtils::ciEqual(myCell.mRegion.getRefIdString(), playerCell.mRegion.getRefIdString()))
        {
            world->sendWeather();
        }
    }

    hasFinishedInitialTeleportation = true;
    applyPendingSpellsActive();
}

void DedicatedPlayer::applyPendingSpellsActive()
{
    if (pendingSpellsActive.empty())
        return;
    LOG_APPEND(TimedLog::LOG_INFO, "- %d active spells change(s) of %s applied once placed",
        (int) pendingSpellsActive.size(), npc.mName.c_str());
    std::vector<SpellsActiveChanges> pending;
    pending.swap(pendingSpellsActive);
    for (const SpellsActiveChanges& changes : pending)
    {
        spellsActiveChanges = changes;
        if (changes.action == SpellsActiveChanges::ADD)
            addSpellsActive();
        else if (changes.action == SpellsActiveChanges::REMOVE)
            removeSpellsActive();
        else
            setSpellsActive();
    }
}

void DedicatedPlayer::playAnimation()
{
    MWBase::Environment::get().getMechanicsManager()->playAnimationGroup(getPtr(),
        animation.groupname, animation.mode, animation.count, animation.persist);
}

void DedicatedPlayer::playSpeech()
{
    MWBase::Environment::get().getSoundManager()->say(getPtr(), Misc::ResourceHelpers::correctSoundPath(VFS::Path::Normalized(sound))); // say() no longer adds "sound/" (as OpCommand Say)

    MWBase::WindowManager *winMgr = MWBase::Environment::get().getWindowManager();
    ESM::RefId caption = MWBase::Environment::get().getDialogueManager()->getVoiceCaption(ESM::RefId::stringRefId(sound));
    if (!caption.empty() && Settings::gui().mSubtitles)
        winMgr->messageBox(caption.getRefIdString(), MWGui::ShowInDialogueMode_Never);
}

void DedicatedPlayer::equipItem(std::string itemId, bool noSound)
{
    if (ptr.isEmpty()) return;
    for (const auto& itemPtr : ptr.getClass().getInventoryStore(ptr))
    {
        if (::Misc::StringUtils::ciEqual(netId(itemPtr.getCellRef().getRefId()), itemId))
        {
            std::shared_ptr<MWWorld::Action> action = itemPtr.getClass().use(itemPtr);
            action->execute(ptr, noSound);
            break;
        }
    }
}

void DedicatedPlayer::die()
{
    // Their client clears its own without a word, but the abilities stay
    std::erase_if(statusSpells, [](const StatusSpell& status) { return !status.mAbility; });
    if (ptr.isEmpty()) return;
    MWMechanics::DynamicStat<float> health;
    creatureStats.mDead = true;
    health.readState(creatureStats.mDynamic[0]);
    health.setCurrent(0);
    health.writeState(creatureStats.mDynamic[0]);

    ptr.getClass().getCreatureStats(ptr).setHealth(health);
}

void DedicatedPlayer::resurrect()
{
    creatureStats.mDead = false;
    drawState = static_cast<char>(MWMechanics::DrawState::Nothing);
    // Full base health until their own client sends it, as CreatureStats::resurrect
    creatureStats.mDynamic[0].mCurrent = std::max(1.f, creatureStats.mDynamic[0].mBase);

    MWBase::Environment::get().getMechanicsManager()->resurrect(getPtr());

    MWMechanics::DynamicStat<float> health;
    health.readState(creatureStats.mDynamic[0]);
    getPtr().getClass().getCreatureStats(getPtr()).setHealth(health);
}

void DedicatedPlayer::addSpellsActive()
{
    if (!hasFinishedInitialTeleportation)
    {
        pendingSpellsActive.push_back(spellsActiveChanges);
        return;
    }
    if (ptr.isEmpty()) return;
    // No createSpellGfx: ActiveSpells plays the effect VFX itself when it applies them and removes them with the
    // effect, while createSpellGfx left looping VFX (fire...) that nothing removed
    for (const auto& activeSpell : spellsActiveChanges.activeSpells)
        ActiveSpellSync::addReceived(getPtr(), activeSpell);
}

void DedicatedPlayer::removeSpellsActive()
{
    if (!hasFinishedInitialTeleportation)
    {
        pendingSpellsActive.push_back(spellsActiveChanges);
        return;
    }
    if (ptr.isEmpty()) return;
    // Stacking spells: the instance named by its timestamp
    for (const auto& activeSpell : spellsActiveChanges.activeSpells)
        ActiveSpellSync::removeReceived(getPtr(), activeSpell, false);
}

void DedicatedPlayer::setSpellsActive()
{
    if (!hasFinishedInitialTeleportation)
    {
        pendingSpellsActive.push_back(spellsActiveChanges);
        return;
    }
    MWMechanics::ActiveSpells& activeSpells = getPtr().getClass().getCreatureStats(getPtr()).getActiveSpells();
    activeSpells.clear(getPtr());

    // Proceed by adding spells active
    addSpellsActive();
}

void DedicatedPlayer::updateStatusSpells()
{
    const auto& spells = MWBase::Environment::get().getESMStore()->get<ESM::Spell>();

    if (spellsActiveChanges.action == SpellsActiveChanges::SET)
        statusSpells.clear();

    for (const ActiveSpell& changed : spellsActiveChanges.activeSpells)
    {
        const ESM::Spell* record = spells.search(ESM::RefId::stringRefId(changed.id));
        const bool permanent = record != nullptr && record->mData.mType != ESM::Spell::ST_Spell
            && record->mData.mType != ESM::Spell::ST_Power;
        const bool ability = permanent && record->mData.mType == ESM::Spell::ST_Ability;

        const bool removal = spellsActiveChanges.action == SpellsActiveChanges::REMOVE;
        const bool dated = changed.timestampDay != 0 || changed.timestampHour != 0;
        // A spell that does not stack has one instance, which a new one replaces; the end of the former one leaves it alone
        const bool byDate = changed.isStackingSpell || (removal && dated && !permanent);
        std::erase_if(statusSpells, [&](const StatusSpell& status) {
            return Misc::StringUtils::ciEqual(status.mSpell.id, changed.id)
                && (!byDate
                    || (status.mSpell.timestampDay == changed.timestampDay
                        && std::abs(status.mSpell.timestampHour - changed.timestampHour) < 0.00005));
        });
        if (!removal)
            statusSpells.push_back({ changed, permanent, ability });
    }
}

void DedicatedPlayer::expireStatusSpells(float dt)
{
    for (StatusSpell& status : statusSpells)
    {
        if (status.mPermanent)
            continue;
        std::erase_if(status.mSpell.params.mEffects, [dt](ESM::ActiveEffect& effect) {
            if (effect.mDuration == -1.f)
                return false;
            effect.mTimeLeft -= dt;
            return effect.mTimeLeft <= 0.f;
        });
    }
    std::erase_if(statusSpells, [](const StatusSpell& status) { return status.mSpell.params.mEffects.empty(); });
}

void DedicatedPlayer::updateMarker()
{
    if (!markerEnabled)
    {
        return;
    }

    GuiController* gui = Main::get().getGuiController();

    if (gui->mPlayerMarkers.contains(marker))
    {
        gui->mPlayerMarkers.deleteMarker(marker);
        marker = gui->createMarker(guid);
        gui->mPlayerMarkers.addMarker(marker);
    }
    else
    {
        // Rebuild the marker, the one kept since it was removed has a stale cell and position
        marker = gui->createMarker(guid);
        gui->mPlayerMarkers.addMarker(marker, true);
    }
}

void DedicatedPlayer::enableMarker()
{
    markerEnabled = true;
    updateMarker();
}

void DedicatedPlayer::removeMarker()
{
    if (!markerEnabled)
        return;

    markerEnabled = false;
    GuiController* gui = Main::get().getGuiController();

    if (gui->mPlayerMarkers.contains(marker))
    {
        Main::get().getGuiController()->mPlayerMarkers.deleteMarker(marker);
    }
}

void DedicatedPlayer::createReference(const ESM::RefId& recId)
{
    MWBase::World *world = MWBase::Environment::get().getWorld();

    reference = new MWWorld::ManualRef(world->getStore(), recId, 1);

    LOG_APPEND(TimedLog::LOG_INFO, "- Creating new reference pointer for %s", npc.mName.c_str());

    ptr = world->placeObject(reference->getPtr(), Main::get().getCellController()->getCellStore(cell), position);

    // A new reference (first one, or a shapeshift): drop the marker still shown for the previous one, then rebuild it
    removeMarker();
    enableMarker();
}

void DedicatedPlayer::deleteReference()
{
    MWBase::World *world = MWBase::Environment::get().getWorld();

    LOG_APPEND(TimedLog::LOG_INFO, "- Deleting reference");
    world->deleteObject(ptr);
    delete reference;
    reference = nullptr;
}

MWWorld::Ptr DedicatedPlayer::getPtr()
{
    return ptr;
}

MWWorld::ManualRef *DedicatedPlayer::getRef()
{
    return reference;
}

void DedicatedPlayer::setPtr(const MWWorld::Ptr& newPtr)
{
    ptr = newPtr;
}

void DedicatedPlayer::reloadPtr()
{
    MWBase::World *world = MWBase::Environment::get().getWorld();
    world->disable(ptr);
    world->enable(ptr);
}
