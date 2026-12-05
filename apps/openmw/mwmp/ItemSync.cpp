#include <chrono>
#include <utility>
#include <vector>

#include <components/esm3/loadalch.hpp>
#include <components/esm3/loadappa.hpp>
#include <components/esm3/loadarmo.hpp>
#include <components/esm3/loadbook.hpp>
#include <components/esm3/loadclot.hpp>
#include <components/esm3/loadingr.hpp>
#include <components/esm3/loadlock.hpp>
#include <components/esm3/loadmisc.hpp>
#include <components/esm3/loadprob.hpp>
#include <components/esm3/loadrepa.hpp>
#include <components/esm3/loadweap.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/Utils.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwgui/inventorywindow.hpp"
#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/drawstate.hpp"
#include "../mwmechanics/npcstats.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/containerstore.hpp"
#include "../mwworld/inventorystore.hpp"
#include "../mwworld/player.hpp"

#include "ItemSync.hpp"
#include "LocalPlayer.hpp"
#include "Main.hpp"
#include "NetId.hpp"
#include "Networking.hpp"

using namespace mwmp;

void mwmp::ItemSync::useQuickKeyItem(const MWWorld::Ptr& item, bool magic)
{
    // The single player code of QuickKeysMenu::activateQuickKey (OpenMW 0.52); InventoryWindow::useItem tells
    // the server
    MWBase::WindowManager* windowManager = MWBase::Environment::get().getWindowManager();
    MWWorld::Player& worldPlayer = MWBase::Environment::get().getWorld()->getPlayer();
    const MWWorld::Ptr player = MWBase::Environment::get().getWorld()->getPlayerPtr();
    MWWorld::InventoryStore& store = player.getClass().getInventoryStore(player);
    if (!magic)
    {
        if (!store.isEquipped(item))
            windowManager->useItem(item);
        // change draw state only if the item is in player's right hand
        const MWWorld::ConstContainerStoreIterator rightHand
            = store.getSlot(MWWorld::InventoryStore::Slot_CarriedRight);
        if (rightHand != store.end() && item == *rightHand)
            worldPlayer.setDrawState(MWMechanics::DrawState::Weapon);
        return;
    }

    // equip, if it can be equipped and isn't yet equipped
    if (!item.getClass().getEquipmentSlots(item).first.empty() && !store.isEquipped(item))
    {
        windowManager->useItem(item);
        // make sure that item was successfully equipped
        if (!store.isEquipped(item))
            return;
    }
    MWWorld::ContainerStoreIterator it = store.begin();
    for (; it != store.end(); ++it)
        if (*it == item)
            break;
    if (it == store.end())
        return;
    store.setSelectedEnchantItem(it);
    // to reset WindowManager::mSelectedSpell immediately
    windowManager->setSelectedEnchantItem(*it);
    worldPlayer.setDrawState(MWMechanics::DrawState::Spell);
}

namespace
{
    // Uses already made here and told to the server, waiting for their echo (lower case refId, time sent)
    std::vector<std::pair<std::string, std::chrono::steady_clock::time_point>> sToldItemUses;
    constexpr std::chrono::seconds sToldItemUseTimeout{ 5 };
    // Set while an echo nobody asked for is applied, so that use is not told back to the server
    bool sApplyingServerItemUse = false;

    std::string itemUseKey(const MWWorld::Ptr& item)
    {
        return Misc::StringUtils::lowerCase(item.getCellRef().getRefId().getRefIdString());
    }
}

void mwmp::ItemSync::notifyItemUse(const MWWorld::Ptr& item)
{
    if (sApplyingServerItemUse || !mwmp::Main::isConnected())
        return;
    const auto now = std::chrono::steady_clock::now();
    // A refused use gets no echo: forgotten after the timeout (an echo later than that means a lost connection)
    std::erase_if(sToldItemUses, [&](const auto& told) { return now - told.second > sToldItemUseTimeout; });
    sToldItemUses.emplace_back(itemUseKey(item), now);
    mwmp::Main::get().getLocalPlayer()->sendItemUse(item);
}

bool mwmp::ItemSync::isEchoOfToldItemUse(const std::string& refId)
{
    const std::string key = Misc::StringUtils::lowerCase(refId);
    const auto now = std::chrono::steady_clock::now();
    const auto told = std::find_if(sToldItemUses.begin(), sToldItemUses.end(),
        [&](const auto& entry) { return entry.first == key && now - entry.second <= sToldItemUseTimeout; });
    if (told != sToldItemUses.end())
    {
        sToldItemUses.erase(told);
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Item use echo of a use already made here, ignored");
        return true;
    }
    return false;
}

void mwmp::ItemSync::onItemUseEcho(const MWWorld::Ptr& item, bool magic, char drawState)
{
    // Asked by a server script: applied as in 0.8.1 (same rules as a quick key for a magic item)
    const MWWorld::Ptr player = MWBase::Environment::get().getWorld()->getPlayerPtr();
    MWWorld::InventoryStore& store = player.getClass().getInventoryStore(player);
    const bool useIt = !magic || (!item.getClass().getEquipmentSlots(item).first.empty() && !store.isEquipped(item));
    sApplyingServerItemUse = true;
    if (useIt)
        MWBase::Environment::get().getWindowManager()->getInventoryWindow()->useItem(item);
    sApplyingServerItemUse = false;
    if (magic)
    {
        MWWorld::ContainerStoreIterator it = store.begin();
        for (; it != store.end(); ++it)
            if (*it == item)
                break;
        store.setSelectedEnchantItem(it);
        if (it != store.end())
            MWBase::Environment::get().getWindowManager()->setSelectedEnchantItem(*it);
    }
    if (drawState != static_cast<char>(MWMechanics::DrawState::Nothing))
        player.getClass().getNpcStats(player).setDrawState(static_cast<MWMechanics::DrawState>(drawState));
}

// Tool wear was never sent in 0.8.1, so a used hammer, lockpick or probe came back new
// after reconnecting. Replace the tool's stack on the server with one carrying the new charge.
void mwmp::ItemSync::wearTool(const MWWorld::Ptr& tool, int usesLeft, bool sendToServer)
{
    mwmp::Item oldTool = getItem(tool, 1);
    tool.getCellRef().setCharge(usesLeft);

    if (!sendToServer)
        return;

    mwmp::LocalPlayer* localPlayer = mwmp::Main::get().getLocalPlayer();

    if (usesLeft > 0)
        localPlayer->sendItemChange(getItem(tool, 1), mwmp::InventoryChanges::ADD);
    localPlayer->sendItemChange(oldTool, mwmp::InventoryChanges::REMOVE);
}

mwmp::Item mwmp::ItemSync::getItem(const MWWorld::Ptr& itemPtr, int count)
{
    mwmp::Item item;

    if (itemPtr.getClass().isGold(itemPtr))
        item.refId = MWWorld::ContainerStore::sGoldId.getRefIdString();
    else
        item.refId = mwmp::netId(itemPtr.getCellRef().getRefId());

    item.count = count;
    item.charge = itemPtr.getCellRef().getCharge();
    item.enchantmentCharge = itemPtr.getCellRef().getEnchantmentCharge();
    item.soul = mwmp::netId(itemPtr.getCellRef().getSoul());

    return item;
}

bool mwmp::ItemSync::doesEffectListContainEffect(const ESM::EffectList& effectList, short effectId, short attributeId, short skillId)
{
    const ESM::RefId effectRefId = ESM::MagicEffect::indexToRefId(effectId);
    const ESM::RefId attrRefId = (attributeId >= 0) ? ESM::Attribute::indexToRefId(attributeId) : ESM::RefId{};
    const ESM::RefId skillRefId = (skillId >= 0) ? ESM::Skill::indexToRefId(skillId) : ESM::RefId{};
    for (const auto &effect : effectList.mList)
    {
        if (effect.mData.mEffectID == effectRefId)
        {
            if (attributeId == -1 || effect.mData.mAttribute == attrRefId)
            {
                if (skillId == -1 || effect.mData.mSkill == skillRefId)
                {
                    return true;
                }
            }
        }
    }

    return false;
}

void mwmp::ItemSync::unequipItemsByEffect(const MWWorld::Ptr& ptr, short enchantmentType, const ESM::RefId& effectId, short attributeId, short skillId)
{
    MWBase::World *world = MWBase::Environment::get().getWorld();
    MWWorld::InventoryStore &ptrInventory = ptr.getClass().getInventoryStore(ptr);
    const int effectIdx = ESM::MagicEffect::refIdToIndex(effectId);
    if (effectIdx < 0) return;
    unequipItemsByEffect(ptr, enchantmentType, static_cast<short>(effectIdx), attributeId, skillId);
}

void mwmp::ItemSync::unequipItemsByEffect(const MWWorld::Ptr& ptr, short enchantmentType, short effectId, short attributeId, short skillId)
{
    MWBase::World *world = MWBase::Environment::get().getWorld();
    MWWorld::InventoryStore &ptrInventory = ptr.getClass().getInventoryStore(ptr);

    for (int slot = 0; slot < MWWorld::InventoryStore::Slots; slot++)
    {
        if (ptrInventory.getSlot(slot) != ptrInventory.end())
        {
            MWWorld::ConstContainerStoreIterator itemIterator = ptrInventory.getSlot(slot);
            ESM::RefId enchantmentId = itemIterator->getClass().getEnchantment(*itemIterator);

            if (!enchantmentId.empty())
            {
                const ESM::Enchantment* enchantment = world->getStore().get<ESM::Enchantment>().find(enchantmentId);

                if (enchantment->mData.mType == enchantmentType && doesEffectListContainEffect(enchantment->mEffects, effectId, attributeId, skillId))
                    ptrInventory.unequipSlot(slot);
            }
        }
    }
}

MWWorld::Ptr mwmp::ItemSync::getItemPtrFromStore(const mwmp::Item& item, MWWorld::ContainerStore& store)
{
    MWWorld::Ptr closestPtr;

    for (auto storeIterator = store.begin(); storeIterator != store.end(); ++storeIterator)
    {
        // Enchantment charges are often in the process of refilling themselves, so don't check for them here
        if (Misc::StringUtils::ciEqual(item.refId, mwmp::netId(storeIterator->getCellRef().getRefId())) &&
            item.count == storeIterator->getCellRef().getCount() &&
            item.charge == storeIterator->getCellRef().getCharge() &&
            Misc::StringUtils::ciEqual(item.soul, mwmp::netId(storeIterator->getCellRef().getSoul())))
        {
            // If we have no closestPtr, set it to the Ptr corresponding to this storeIterator; otherwise, make
            // sure the storeIterator's enchantmentCharge is closer to our goal than that of the previous closestPtr
            if (closestPtr.isEmpty() || abs(storeIterator->getCellRef().getEnchantmentCharge() - item.enchantmentCharge) <
                abs(closestPtr.getCellRef().getEnchantmentCharge() - item.enchantmentCharge))
            {
                closestPtr = *storeIterator;
            }
        }
    }

    return closestPtr;
}
