#ifndef OPENMW_MWMP_CONTAINERSYNC_HPP
#define OPENMW_MWMP_CONTAINERSYNC_HPP

#include <vector>

#include "../mwworld/ptr.hpp"

namespace MWGui
{
    class ItemModel;
}

namespace mwmp
{
    /*
        tes3mp addition (coop 0.52): multiplayer side of the container, barter and inventory windows.

        The server is authoritative over container contents: instead of moving items on this client, the
        windows ask the server through an ID_CONTAINER packet and its reply moves the items. Every
        ID_CONTAINER sent by the GUI is built here, by sendContainer().
    */
    class ContainerSync
    {
    public:
        // The container window opens or closes on this container
        static void onOpen(const MWWorld::Ptr& container);
        static void onClose();

        // Take count items of a stack from the open container, by drag and drop or by quick transfer.
        // The server's reply puts a dragged item on the cursor and a quick transfer straight into the inventory.
        static void requestTake(const MWWorld::Ptr& container, const MWWorld::Ptr& item, int count, bool quickTransfer);
        // Place of an item in the open container, which another player may have changed meanwhile; -1: no longer there
        static int findItem(MWGui::ItemModel& model, const MWWorld::Ptr& item);
        // Take All button: every item the player is allowed to take, in one packet
        static void requestTakeAll(const MWWorld::Ptr& container, MWGui::ItemModel& model);
        // Drop count items held on the cursor into the open container
        static void requestDrop(const MWWorld::Ptr& container, const MWWorld::Ptr& item, int count);

        // Item models (bartering): add count items to a container. False if this container is not synchronized
        // and the item has to be added locally.
        static bool requestAdd(const MWWorld::Ptr& container, const MWWorld::Ptr& item, int count);
        // Item models (bartering): remove up to toRemove items of this stack, toRemove is decreased by the
        // stack's count. False for the container open in the container window (its drag and drop is synchronized
        // instead) or a container that is not synchronized: the item has to be removed locally.
        static bool requestRemove(const MWWorld::Ptr& container, const MWWorld::Ptr& stack, int& toRemove);

        // An object leaves the world through a window (item picked up or bought, corpse disposed of):
        // ID_OBJECT_DELETE, the server deletes it for everyone
        static void requestDelete(const MWWorld::Ptr& object);
        // An item dropped from the inventory into the world: ID_OBJECT_PLACE. The caller deletes the local copy,
        // the server sends the object back to everyone with a unique mpNum of its own.
        static void requestPlace(const MWWorld::Ptr& dropped);
        // Bartering: the merchant's gold pool changes by -balance, set by the server
        static void requestMerchantGold(const MWWorld::Ptr& merchant, int balance);

        // True once for each quick transfer waiting for the server's reply
        static bool consumeQuickTransfer();

    private:
        struct Item
        {
            MWWorld::Ptr ptr;
            int count;
            int actionCount;
        };

        static bool sendContainer(const MWWorld::Ptr& container, int action, int subAction,
            const std::vector<Item>& items, const char* what);
        static MWWorld::Ptr withCell(const MWWorld::Ptr& container, const char* what);

        static int sPendingQuickTransfers;
    };
}

#endif
