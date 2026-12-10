#ifndef OPENMW_MWMP_ACTIVESPELLSYNC_HPP
#define OPENMW_MWMP_ACTIVESPELLSYNC_HPP

#include <string>
#include <vector>

#include <components/esm/refid.hpp>

#include "../mwmechanics/activespells.hpp"
#include "../mwworld/ptr.hpp"
#include "../mwworld/timestamp.hpp"

namespace mwmp
{
    struct ActiveSpell;

    // Network side of MWMechanics::ActiveSpells, called from one-line hooks in apps/openmw/mwmechanics/activespells.cpp
    // and from the active spell packet handlers of the players and actors.
    //
    // Identity of an instance on the network: the game timestamp of its addition, chosen by the client that added it
    // (unique among its own instances, see stampAddition) and sent with the addition and with the removal. The server
    // keeps it with the instance and sends it back when it restores active spells (connection, reconnection, cell
    // load). A copy received from the network gets the active spell id "net:<spell>@<day>:<hour>#<n>", so that a
    // removal reaches exactly that instance and so that the copy is never sent back.
    namespace ActiveSpellSync
    {
        using Params = MWMechanics::ActiveSpells::ActiveSpellParams;
        using Collection = MWMechanics::ActiveSpells::Collection;

        // Instances already active when ActiveSpells::update starts adding its queue (local player and local actors)
        struct QueueSnapshot
        {
            bool mActive = false;
            std::vector<ESM::RefId> mKnown;
        };
        // Drops the harmful effects that the server's PvP rule forbids (local player), then remembers which
        // instances are already active
        QueueSnapshot prepareQueue(const MWWorld::Ptr& actor, std::vector<Params>& queue, const Collection& spells);
        // Sends the addition of every instance that the queue made active (copies received from the network excluded)
        void sendAdded(const MWWorld::Ptr& actor, const QueueSnapshot& snapshot, const Collection& spells);

        // Sends the addition of a permanent effect (ability, disease, curse) that the local player's spellbook made active
        void onAbilityAdded(const MWWorld::Ptr& actor, const Params& spell);

        // Constant effect of the item that the local player has in this slot, about to become active: with the
        // magnitudes that the server restored at the connection for this item and slot, if any (rolled when the item
        // was equipped, kept as a saved game keeps them in single player), instead of a new roll. Used once
        Params equipmentParams(const MWWorld::Ptr& actor, int slot, Params params);
        // Sends the addition of the constant effect of an item that the local player has equipped (restored or not)
        void onEquipmentAdded(const MWWorld::Ptr& actor, const Params& spell, int slot);
        // Sends the removal of the constant effect of an item that the local player no longer has equipped
        void onEquipmentRemoved(const MWWorld::Ptr& actor, const Params& spell);
        // Inventory slot of the item of a constant effect of this actor, -1 if it is not one
        int equipmentSlotOf(const MWWorld::Ptr& actor, const Params& spell);
        // Forgets the restored magnitudes not used yet (before the server restores the active spells again)
        void clearRestoredEquipment();

        // Sends the removal of an instance once its last effect is gone (the others remove the whole instance)
        void onEffectRemoved(const MWWorld::Ptr& actor, const Params& spell);
        // Sends the removal of an instance removed as a whole
        void onSpellRemoved(const MWWorld::Ptr& actor, const Params& spell);
        // While one exists, no removal is sent. Used by ActiveSpells::clear (load, death, rebuild of the player): the
        // server is the source on loading, and every client clears its own copy of a dying actor
        struct RemovalMute
        {
            RemovalMute();
            ~RemovalMute();
            bool mPrevious;
        };

        // Applies an addition (ADD, or SET when the server restores active spells) received from the server. The
        // constant effect of an item is not added as it is: the local player's own is kept for equipmentParams, and
        // another player's reaches this client through that player's stats
        void addReceived(const MWWorld::Ptr& actor, const ActiveSpell& spell);
        // Applies a removal received from the server. localPlayer: also look among the instances added here
        void removeReceived(const MWWorld::Ptr& actor, const ActiveSpell& spell, bool localPlayer);

        // Timestamp identifying a new instance of this client, sent with its addition
        MWWorld::TimeStamp stampAddition(const ESM::RefId& activeSpellId);
        // Timestamp of an instance of this client: the one it already has (sent with its addition, or kept by the
        // server for a restored instance), otherwise a new one
        MWWorld::TimeStamp stampOf(const ESM::RefId& activeSpellId);

        // Links a summoned creature received from the server to the first summon effect of this kind that has no
        // creature yet, so that the creature is removed when the effect ends
        bool linkSummonedCreature(MWMechanics::ActiveSpells& spells, const ESM::RefId& effectId, ESM::RefNum creature);
        // Removes the effects of this kind with this attribute argument from every instance (stats set by the server)
        void purgeEffectByArg(MWMechanics::ActiveSpells& spells, const ESM::RefId& effectId, int effectArg);

        // A spell id unknown to the store (potion, enchantment...): its instances stack
        bool isStackingSpell(const std::string& id);

        // Forgets the timestamps of the previous server (return to the server browser)
        void reset();
    }
}

#endif
