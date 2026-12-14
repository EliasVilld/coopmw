#include "ContainerSync.hpp"

#include <algorithm>

#include <components/openmw-mp/TimedLog.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwbase/world.hpp"

#include "../mwgui/inventorywindow.hpp"
#include "../mwgui/itemmodel.hpp"
#include "../mwgui/mode.hpp"

#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/creaturestats.hpp"

#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/containerstore.hpp"

#include "ClientExtension.hpp"
#include "LocalPlayer.hpp"
#include "Main.hpp"
#include "Networking.hpp"
#include "ObjectList.hpp"

namespace mwmp
{
    int ContainerSync::sPendingQuickTransfers = 0;
    std::vector<ContainerSync::PendingTake> ContainerSync::sPendingTakes;

    // A pickup the server never answered (deletion refused for another reason) no longer blocks a new attempt
    static constexpr std::chrono::seconds sPendingTakeTimeout{ 2 };

    void ContainerSync::onOpen(const MWWorld::Ptr& container)
    {
        Main::get().getLocalPlayer()->storeCurrentContainer(container);
        LOG_MESSAGE_SIMPLE(ClientExtension::traceLevel(), "Opening container %s %u-%u, cell: %s",
            container.getCellRef().getRefId().toDebugString().c_str(), container.getCellRef().getMpRefNum(),
            container.getCellRef().getMpNum(), container.getCell() ? "yes" : "NONE");
    }

    void ContainerSync::onClose()
    {
        Main::get().getLocalPlayer()->clearCurrentContainer();
        sPendingQuickTransfers = 0;
    }

    void ContainerSync::requestTake(
        const MWWorld::Ptr& container, const MWWorld::Ptr& item, int count, bool quickTransfer)
    {
        const char* what = quickTransfer ? "transfer" : "drag";
        if (!sendContainer(container, BaseObjectList::REMOVE, BaseObjectList::DRAG,
                { { item, item.getCellRef().getCount(), count } }, what))
            return;

        if (quickTransfer)
        {
            ++sPendingQuickTransfers;
            MWBase::Environment::get().getWindowManager()->playSound(item.getClass().getUpSoundId(item));
        }
    }

    int ContainerSync::findItem(MWGui::ItemModel& model, const MWWorld::Ptr& item)
    {
        for (size_t i = 0; i < model.getItemCount(); ++i)
            if (model.getItem(static_cast<MWGui::ItemModel::ModelIndex>(i)).mBase == item)
                return static_cast<int>(i);
        return -1;
    }

    void ContainerSync::requestTakeAll(const MWWorld::Ptr& container, MWGui::ItemModel& model)
    {
        // Checked before the loop: taking items may be a crime, only commit it for a request that is sent
        const MWWorld::Ptr resolved = withCell(container, "take all");
        if (resolved.isEmpty())
            return;

        std::vector<Item> items;
        for (size_t i = 0; i < model.getItemCount(); ++i)
        {
            const MWGui::ItemStack& stack = model.getItem(static_cast<MWGui::ItemModel::ModelIndex>(i));

            // Trigger crimes related to the attempted taking of these items, if applicable
            if (!model.onTakeItem(stack.mBase, static_cast<int>(stack.mCount)))
                break;

            const int count = static_cast<int>(stack.mCount);
            items.push_back({ stack.mBase, count, count });
        }

        if (!items.empty())
            sendContainer(resolved, BaseObjectList::REMOVE, BaseObjectList::TAKE_ALL, items, "take all");
    }

    void ContainerSync::requestDrop(const MWWorld::Ptr& container, const MWWorld::Ptr& item, int count)
    {
        sendContainer(container, BaseObjectList::ADD, BaseObjectList::DROP, { { item, count, 0 } }, "drop");
    }

    bool ContainerSync::requestAdd(const MWWorld::Ptr& container, const MWWorld::Ptr& item, int count)
    {
        return sendContainer(
            container, BaseObjectList::ADD, BaseObjectList::NONE, { { item, count, 0 } }, "add (done locally)");
    }

    bool ContainerSync::requestRemove(const MWWorld::Ptr& container, const MWWorld::Ptr& stack, int& toRemove)
    {
        const CurrentContainer& current = Main::get().getLocalPlayer()->currentContainer;
        if (current.refNum == container.getCellRef().getMpRefNum()
            && current.mpNum == container.getCellRef().getMpNum())
            return false;

        const int stackCount = stack.getCellRef().getCount();
        if (!sendContainer(container, BaseObjectList::REMOVE, BaseObjectList::NONE, { { stack, stackCount, toRemove } },
                "remove (done locally)"))
            return false;

        toRemove -= stackCount;
        return true;
    }

    void ContainerSync::requestDelete(const MWWorld::Ptr& object)
    {
        ObjectList* objectList = Main::get().getNetworking()->getObjectList();
        objectList->reset();
        objectList->packetOrigin = CLIENT_GAMEPLAY;
        objectList->addObjectGeneric(object);
        objectList->sendObjectDelete();
    }

    void ContainerSync::requestWorldTake(const MWWorld::Ptr& object)
    {
        sendWorldTake(object, TakeTarget::Activation);
    }

    bool ContainerSync::requestWorldDrag(const MWWorld::Ptr& object, bool toCursor)
    {
        if (!Main::isConnected())
            return false;
        sendWorldTake(object, toCursor ? TakeTarget::Cursor : TakeTarget::InventoryWindow);
        return true;
    }

    void ContainerSync::sendWorldTake(const MWWorld::Ptr& object, TakeTarget target)
    {
        const auto now = std::chrono::steady_clock::now();
        const unsigned int refNum = object.getCellRef().getMpRefNum();
        const unsigned int mpNum = object.getCellRef().getMpNum();

        std::erase_if(sPendingTakes, [&](const PendingTake& take) { return now - take.sent > sPendingTakeTimeout; });
        for (const PendingTake& take : sPendingTakes)
        {
            if (take.refNum == refNum && take.mpNum == mpNum)
                return;
        }

        sPendingTakes.push_back({ refNum, mpNum, now, target });
        LOG_MESSAGE_SIMPLE(ClientExtension::traceLevel(), "Asking the server to take %s %u-%u",
            object.getCellRef().getRefId().toDebugString().c_str(), refNum, mpNum);
        requestDelete(object);
    }

    void ContainerSync::finishWorldTake(const MWWorld::Ptr& object, bool ownDeletion)
    {
        const unsigned int refNum = object.getCellRef().getMpRefNum();
        const unsigned int mpNum = object.getCellRef().getMpNum();
        const auto found = std::find_if(sPendingTakes.begin(), sPendingTakes.end(),
            [&](const PendingTake& take) { return take.refNum == refNum && take.mpNum == mpNum; });
        if (found == sPendingTakes.end())
            return;
        const TakeTarget target = found->target;
        sPendingTakes.erase(found);
        if (ownDeletion)
            giveWorldItem(object, target);
    }

    void ContainerSync::giveWorldItem(const MWWorld::Ptr& object, TakeTarget target)
    {
        const MWWorld::Ptr player = MWMechanics::getPlayer();
        int count = object.getCellRef().getCount();
        if (object.getClass().isGold(object))
            count *= object.getClass().getValue(object);

        LOG_APPEND(TimedLog::LOG_VERBOSE, "-- Taken by the local player, count %i", count);
        MWBase::Environment::get().getMechanicsManager()->itemTaken(player, object, MWWorld::Ptr(), count);
        const MWWorld::Ptr item = *player.getClass().getContainerStore(player).add(object, count);
        if (target == TakeTarget::Activation)
            return;

        MWBase::WindowManager* windowManager = MWBase::Environment::get().getWindowManager();
        const MWGui::GuiMode mode = windowManager->getMode();
        if (mode == MWGui::GM_Inventory || mode == MWGui::GM_Container)
            windowManager->getInventoryWindow()->showPickedUpItem(item, count, target == TakeTarget::Cursor);
        else // Window closed meanwhile: the item just stays in the inventory
            windowManager->playSound(item.getClass().getUpSoundId(item));
    }

    void ContainerSync::requestPlace(const MWWorld::Ptr& dropped)
    {
        ObjectList* objectList = Main::get().getNetworking()->getObjectList();
        objectList->reset();
        objectList->packetOrigin = CLIENT_GAMEPLAY;
        objectList->addObjectPlace(dropped, true);
        objectList->sendObjectPlace();
    }

    void ContainerSync::requestMerchantGold(const MWWorld::Ptr& merchant, int balance)
    {
        const MWMechanics::CreatureStats& stats = merchant.getClass().getCreatureStats(merchant);
        ObjectList* objectList = Main::get().getNetworking()->getObjectList();
        objectList->reset();
        objectList->packetOrigin = CLIENT_GAMEPLAY;
        objectList->addObjectMiscellaneous(merchant, stats.getGoldPool() - balance,
            stats.getLastRestockTime().getHour(), stats.getLastRestockTime().getDay());
        objectList->sendObjectMiscellaneous();
    }

    bool ContainerSync::consumeQuickTransfer()
    {
        if (sPendingQuickTransfers <= 0)
            return false;
        --sPendingQuickTransfers;
        return true;
    }

    bool ContainerSync::sendContainer(const MWWorld::Ptr& container, int action, int subAction,
        const std::vector<Item>& items, const char* what)
    {
        const MWWorld::Ptr resolved = withCell(container, what);
        if (resolved.isEmpty())
            return false;

        ObjectList* objectList = Main::get().getNetworking()->getObjectList();
        objectList->reset();
        objectList->packetOrigin = CLIENT_GAMEPLAY;
        objectList->cell = resolved.getCell()->getCell()->getEsm3();
        objectList->action = static_cast<unsigned char>(action);
        objectList->containerSubAction = static_cast<unsigned char>(subAction);

        BaseObject baseObject = objectList->getBaseObjectFromPtr(resolved);
        for (const Item& item : items)
            objectList->addContainerItem(baseObject, item.ptr, item.count, item.actionCount);
        objectList->addBaseObject(baseObject);
        objectList->sendContainer();
        return true;
    }

    // The only guard against a container Ptr without a cell (the packet needs the cell). Such a Ptr used to come
    // from ObjectList::addAllContainers, which built it without its cell store and left it in the world model's
    // registry; it now passes the cell store. If one still shows up, the same object is looked up again in the
    // active cells.
    MWWorld::Ptr ContainerSync::withCell(const MWWorld::Ptr& container, const char* what)
    {
        if (container.isEmpty())
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "Container (empty) has no cell, ignoring %s", what);
            return MWWorld::Ptr();
        }
        if (container.getCell() != nullptr)
            return container;

        const MWWorld::Ptr found = MWBase::Environment::get().getWorld()->searchPtrViaUniqueIndex(
            container.getCellRef().getMpRefNum(), container.getCellRef().getMpNum());
        if (!found.isEmpty() && found.getCell() != nullptr)
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Container %s has no cell, found again in the active cells for %s",
                container.getCellRef().getRefId().toDebugString().c_str(), what);
            return found;
        }

        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "Container %s has no cell, ignoring %s",
            container.getCellRef().getRefId().toDebugString().c_str(), what);
        return MWWorld::Ptr();
    }
}
