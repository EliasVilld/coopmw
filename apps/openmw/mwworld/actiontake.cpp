#include "actiontake.hpp"

/*
    Start of tes3mp addition

    Include additional headers for multiplayer purposes
*/
#include "../mwmp/ContainerSync.hpp"
#include "../mwmp/Main.hpp"
/* End of tes3mp addition */

#include "../mwbase/environment.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwbase/world.hpp"

#include "../mwgui/inventorywindow.hpp"

#include "class.hpp"
#include "containerstore.hpp"

namespace MWWorld
{
    ActionTake::ActionTake(const MWWorld::Ptr& object)
        : Action(true, object)
    {
    }

    void ActionTake::executeImp(const Ptr& actor)
    {
        // When in GUI mode, we should use drag and drop
        if (actor == MWBase::Environment::get().getWorld()->getPlayerPtr())
        {
            MWGui::GuiMode mode = MWBase::Environment::get().getWindowManager()->getMode();
            if (mode == MWGui::GM_Inventory || mode == MWGui::GM_Container)
            {
                MWBase::Environment::get().getWindowManager()->getInventoryWindow()->pickUpObject(getTarget());
                return;
            }
        }

        /*
            Start of tes3mp addition

            The local player only asks the server to take the item (ID_OBJECT_DELETE): it goes into the inventory
            when the server sends the deletion back (ObjectList::deleteObjects), and the server refuses a second
            taker, so two players picking up the same item at once cannot both get it
        */
        if (mwmp::Main::isConnected() && actor == MWBase::Environment::get().getWorld()->getPlayerPtr())
        {
            mwmp::ContainerSync::requestWorldTake(getTarget());
            return;
        }
        /* End of tes3mp addition */

        int count = getTarget().getCellRef().getCount();
        if (getTarget().getClass().isGold(getTarget()))
            count *= getTarget().getClass().getValue(getTarget());

        MWBase::Environment::get().getMechanicsManager()->itemTaken(actor, getTarget(), MWWorld::Ptr(), count);
        MWWorld::Ptr newitem = *actor.getClass().getContainerStore(actor).add(getTarget(), count);

        MWBase::Environment::get().getWorld()->deleteObject(getTarget());
        setTarget(newitem);
    }
}
