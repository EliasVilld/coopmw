#ifndef OPENMW_DEDICATEDPLAYER_HPP
#define OPENMW_DEDICATEDPLAYER_HPP

#include <components/esm3/custommarkerstate.hpp>
#include <components/esm3/loadcrea.hpp>
#include <components/esm3/loadnpc.hpp>
#include <components/openmw-mp/Base/BasePlayer.hpp>

#include "../mwclass/npc.hpp"

#include "../mwmechanics/aisequence.hpp"

#include "../mwworld/manualref.hpp"

#include <map>
#include <RakNetTypes.h>

namespace MWMechanics
{
    class Actor;
}

namespace mwmp
{
    class DedicatedPlayer : public BasePlayer
    {
        friend class PlayerRegistry;

    public:

        void update(float dt);

        void move(float dt);
        void setBaseInfo();
        void setClass();
        void setStatsDynamic();
        void setAnimFlags();
        void setAttributes();
        void setSkills();
        void setEquipment();
        // Completes the equipment when some of it had a record not received yet
        void retryEquipment();
        void setShapeshift();
        void setCell();

        // Bow, crossbow or thrown weapon of this player: a press received right after a shot waits until the copy has
        // released that shot, or the copy would stay with its bow bent and never shoot
        void receiveRangedAttack(const Attack& received);
        void onAttackRelease();

        void playAnimation();
        void playSpeech();

        void equipItem(std::string itemId, bool noSound = false);
        void die();
        void resurrect();

        void addSpellsActive();
        void removeSpellsActive();
        void setSpellsActive();

        // The magic effects shown to the allies of this player: the spells, diseases and curses known from the packets,
        // since the copy of a player who is far away is not updated. The abilities too, told apart: only
        // shown on demand (ClientSettings::allyPermanentEffects)
        struct StatusSpell
        {
            ActiveSpell mSpell;
            bool mPermanent = false;
            bool mAbility = false;
        };
        const std::vector<StatusSpell>& getStatusSpells() const { return statusSpells; }
        // Takes the change just received into account
        void updateStatusSpells();

        void updateMarker();
        void removeMarker();
        void enableMarker();

        void createReference(const ESM::RefId& recId);
        void deleteReference();

        MWWorld::Ptr getPtr();
        MWWorld::ManualRef* getRef();

        void setPtr(const MWWorld::Ptr& newPtr);
        void reloadPtr();

    private:

        DedicatedPlayer(RakNet::RakNetGUID guid);
        virtual ~DedicatedPlayer();

        MWWorld::ManualRef* reference;

        MWWorld::Ptr ptr;

        ESM::CustomMarker marker;
        bool markerEnabled = false;

        std::string previousRace;
        std::string previousCreatureRefId;
        bool previousDisplayCreatureName;

        ESM::RefId creatureRecordId;
        ESM::RefId customClassId; // local record of this player's custom class, made once and then overridden

        bool hasReceivedInitialEquipment;
        bool hasUnknownEquipment = false; // the record of an equipped item has not been received yet
        bool hasFinishedInitialTeleportation;
        // Active spells received before the first placement in a cell, applied once placed (a player who signs in
        // before the world loads has them sent before their first cell)
        std::vector<SpellsActiveChanges> pendingSpellsActive;
        void applyPendingSpellsActive();
        bool isLevitationPurged;

        std::vector<StatusSpell> statusSpells;
        void expireStatusSpells(float dt);

        bool wasJumping;

        bool rangedPressed = false; // last press received, see receiveRangedAttack
        float shotReleaseTime = 0.f; // time left for the copy to release the shot received
    };
}
#endif //OPENMW_DEDICATEDPLAYER_HPP
