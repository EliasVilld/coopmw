#ifndef OPENMW_MWMP_DISPOSITIONSYNC_HPP
#define OPENMW_MWMP_DISPOSITIONSYNC_HPP

#include <optional>
#include <string>

#include "../mwworld/ptr.hpp"

namespace mwmp
{
    // NPC base disposition in coop, carried by the coop channel (CoopChannel, "npc.disposition").
    // The client sends every permanent change of an NPC's base disposition and applies the values the server sends.
    // The server script (files/tes3mp/core-scripts/scripts/npcDisposition.lua) decides what this player sees: its
    // own values (mode "player") or the group's (mode "shared", changes relayed to the others).
    // NPC key: "<refNum>-<mpNum> <refId>", independent of the cell (an NPC that follows the player keeps its key).
    // Channel payloads: "<key>\t<value>" lines; client -> server one change or "?" (values
    // request at login), server -> client one or more values.
    namespace DispositionSync
    {
        constexpr const char* Channel = "npc.disposition";

        // Engine hook: the base disposition of this actor has just changed permanently (script, Lua, crime, end
        // of dialogue). Queued (may run on the Lua thread), sent by update() when it differs from the last known
        // value. Ignored for players and offline
        void onChanged(const MWWorld::Ptr& actor);

        // Engine hook: a dialogue starts with this actor; applies the value received from the server, if any
        void onDialogueStart(const MWWorld::Ptr& actor);

        // Called every frame by LocalPlayer::update: once logged in, sends the queued changes and asks the server for
        // this player's values
        // (payload "?"; the server also learns that this client understands the coop channel)
        void update();

        // Forgets the values of the previous server and asks again after a reconnection
        void reset();

        // NPC key of this actor, empty for a player or a non-NPC
        std::string keyOf(const MWWorld::Ptr& actor);

        // Value received or sent for this key
        std::optional<int> knownValue(const std::string& key);
    }
}

#endif // OPENMW_MWMP_DISPOSITIONSYNC_HPP
