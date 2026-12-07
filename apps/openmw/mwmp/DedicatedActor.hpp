#ifndef OPENMW_DEDICATEDACTOR_HPP
#define OPENMW_DEDICATEDACTOR_HPP

#include <components/openmw-mp/Base/BaseActor.hpp>
#include "../mwmechanics/aisequence.hpp"
#include "../mwworld/manualref.hpp"

namespace mwmp
{
    class DedicatedActor : public BaseActor
    {
    public:

        DedicatedActor();
        virtual ~DedicatedActor();

        void update(float dt);
        void move(float dt);
        void setCell(MWWorld::CellStore *cellStore);
        void setMovementSettings();
        void setPosition();
        void setAnimFlags();
        void setStatsDynamic();
        void setEquipment();
        // Completes the equipment when some of it had a record not received yet
        void retryEquipment();
        void setAi();
        void playAnimation();
        void playSound();

        // Melee press received from the authority, held until the copy has wound up as long as the authority
        void receiveAttackPress();
        void onAttackWindUp(bool instant);

        // Wind ups of copies since the last reset (diagnostics for the test client): delay after the received press,
        // late ones, dropped
        struct AttackHoldStats { int windUps = 0; int late = 0; int dropped = 0; float maxDelay = 0.f; };
        static AttackHoldStats attackHoldStats;

        // The item with this charge, otherwise the same item with another one (the copy wears its items on its own)
        MWWorld::Ptr findItem(const std::string& itemId, int charge);
        void equipItem(std::string itemId, int charge, bool noSound = false);

        void addSpellsActive();
        void removeSpellsActive();
        void setSpellsActive();

        MWWorld::Ptr getPtr();
        void setPtr(const MWWorld::Ptr& newPtr);
        void reloadPtr();

    private:
        MWWorld::Ptr ptr;

        bool hasReceivedInitialEquipment;
        bool hasUnknownEquipment = false; // the record of an equipped item has not been received yet
        bool hasChangedCell;

        // State of the received melee press (see receiveAttackPress)
        enum class AttackHold { None, Pressed, Released };
        AttackHold attackHold = AttackHold::None;
        float attackHoldTime = 0.f; // since the press was received
        float attackHeldFor = 0.f; // how long the authority held it (press to release packets)
        float attackWindUpTime = 0.f; // since the copy started winding up
        bool attackWindUpStarted = false;
        bool attackInstant = false;
        void updateAttackHold(float dt);
        void setAttacking(bool attacking);
    };
}

#endif //OPENMW_DEDICATEDACTOR_HPP
