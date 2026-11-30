#ifndef OPENMW_MWMP_LUAHOOKS_HPP
#define OPENMW_MWMP_LUAHOOKS_HPP

#include <functional>

namespace MWWorld
{
    class Ptr;
    class CellStore;
}

namespace mwmp
{
    // P28, batch (a): world writes made by OpenMW Lua mods, turned into TES3MP 0.8.1 request packets (origin
    // CLIENT_SCRIPT_GLOBAL), like the mwscript hooks. Called from one-line hooks in apps/openmw/mwlua, after the local
    // operation (or right before it, for a removal).
    //
    // Arbitration (batch (b)), by origin of the running code:
    // - LocalPlayer: always sent (whatever the cell authority);
    // - RemotePlayer: never sent (the other player's client sends it); a new object is removed locally until the echo;
    // - Autonomous: sent only by the client with authority over the cell; elsewhere a new object is removed locally
    //   until the echo, other writes stay local (the authority sends the same change).
    namespace LuaHooks
    {
        // P28, batch (b): who triggered the Lua code that is running, carried by global/local events and by delayed
        // actions. LocalPlayer: the local player's scripts, the console, activations/uses by the local player.
        // RemotePlayer: activations/uses by another player, replayed on this client (that player's client shares
        // the result). Autonomous: everything else (onUpdate, timers, onActorActive...), run by every client.
        enum Origin : unsigned char
        {
            Autonomous = 0,
            LocalPlayer = 1,
            RemotePlayer = 2,
        };

        Origin currentOrigin();

        // P5: the scene object of a remote player (DedicatedPlayer, NPC or disguise creature). Such objects are
        // registered in the Lua world model (they get a RefNum, so Lua objects can name them as attacker or caster)
        // but have no local scripts, no onActive, and are not listed in nearby (user decision, CADRAGE-P5.md section 7)
        bool isRemotePlayerObject(const MWWorld::Ptr& ptr);

        // P28, batch (e): whether this client runs the autonomous logic of this cell (openmw.coop isAuthority).
        // Offline: true. Online: the cell is active here and this client holds its authority
        bool hasAuthority(const MWWorld::CellStore* cell);
        // Origin of a handler call made on behalf of this actor (activation, item use, drop, placement)
        Origin originOfActor(const MWWorld::Ptr& actor);
        // Origin of the handlers of the local scripts attached to this object
        Origin originOfScripts(const MWWorld::Ptr& owner);

        // Sets the current origin for its lifetime
        class OriginScope
        {
        public:
            explicit OriginScope(unsigned char origin);
            ~OriginScope();
            OriginScope(const OriginScope&) = delete;
            OriginScope& operator=(const OriginScope&) = delete;

        private:
            Origin mPrevious;
        };

        // Wraps a delayed action so that it runs with the origin current when it was queued
        std::function<void()> bindOrigin(std::function<void()> action);

        // Object teleported by Lua (after teleportNotPlayer). A local-only object (made by createObject, split off a
        // stack, taken out of a container) is sent as a placement or spawn, then deleted locally until the server's
        // echo. A known object: a move within its cell is sent; a move to another cell is not supported (warning).
        void objectTeleported(const MWWorld::Ptr& ptr, const MWWorld::CellStore* sourceCell);

        // Object enabled or disabled by Lua (after the local operation)
        void objectStateChanged(const MWWorld::Ptr& ptr, bool enabled);

        // Scale changed by Lua (after the local operation)
        void objectScaled(const MWWorld::Ptr& ptr, float scale);

        // World object removed by Lua (before the local removal)
        void objectDeleted(const MWWorld::Ptr& ptr);

        // Item added to a container by Lua (after the local addition); removed from one (before the local removal)
        void containerItemAdded(const MWWorld::Ptr& container, const MWWorld::Ptr& item, int count);
        void containerItemRemoved(const MWWorld::Ptr& item, int count);
    }
}

#endif // OPENMW_MWMP_LUAHOOKS_HPP
