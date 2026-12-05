#ifndef OPENMW_MWMP_ITEMSYNC_HPP
#define OPENMW_MWMP_ITEMSYNC_HPP

#include <string>

#include <components/esm/refid.hpp>
#include <components/openmw-mp/Base/BaseStructs.hpp>

#include "../mwworld/ptr.hpp"

namespace ESM
{
    struct EffectList;
}

namespace MWWorld
{
    class ContainerStore;
}

namespace mwmp
{
    // Items of the local player on the network: uses, quick keys, tool wear, items in packets, and equipment taken
    // off when the server lowers what it needs
    namespace ItemSync
    {
        // A quick key on an item or a magic item, used at once as in single player (OpenMW 0.52)
        void useQuickKeyItem(const MWWorld::Ptr& item, bool magic);

        // The local player uses an item at once, as in single
        // player (mods see the same pipeline); InventoryWindow::useItem then tells the server with the 0.8.1
        // ID_PLAYER_ITEM_USE packet, so the server scripts see the use. A server validator cannot undo it.
        void notifyItemUse(const MWWorld::Ptr& item);
        // Echo of ID_PLAYER_ITEM_USE for a use already made here (by refId: the item count it carries is the one
        // before the use): true, the echo is ignored (no second use)
        bool isEchoOfToldItemUse(const std::string& refId);
        // An echo nobody asked for (a server script that makes the player use an item), applied as in 0.8.1
        void onItemUseEcho(const MWWorld::Ptr& item, bool magic, char drawState);

        // Wear of a tool (hammer, lockpick, probe) of the local player, told to the server. Replaces
        // setCharge(usesLeft): sends ADD of the worn tool then REMOVE of the old one (only REMOVE when it is used
        // up; the caller must then remove the tool with avoidSendingInventoryPackets).
        void wearTool(const MWWorld::Ptr& tool, int usesLeft, bool sendToServer);

        mwmp::Item getItem(const MWWorld::Ptr& itemPtr, int count);
        MWWorld::Ptr getItemPtrFromStore(const mwmp::Item& item, MWWorld::ContainerStore& store);

        bool doesEffectListContainEffect(
            const ESM::EffectList& effectList, short effectId, short attributeId = -1, short skillId = -1);
        void unequipItemsByEffect(const MWWorld::Ptr& ptr, short enchantmentType, short effectId,
            short attributeId = -1, short skillId = -1);
        void unequipItemsByEffect(const MWWorld::Ptr& ptr, short enchantmentType, const ESM::RefId& effectId,
            short attributeId = -1, short skillId = -1); // ESM::RefId overload for Qt6/master API
    }
}

#endif // OPENMW_MWMP_ITEMSYNC_HPP
