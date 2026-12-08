#ifndef OPENMW_MWMP_LUACOOP_HPP
#define OPENMW_MWMP_LUACOOP_HPP

#include <optional>
#include <string>

#include <sol/forward.hpp>

namespace osg
{
    class Vec3f;
}

namespace MWWorld
{
    class Ptr;
}

namespace MWLua
{
    struct Context;
    class LuaManager;
}

namespace mwmp
{
    // The openmw.coop Lua package, for mod authors (global, local and player scripts).
    //   coop.isOnline()                -> connected and logged in to a server
    //   coop.isAuthority(cell)         -> this client runs the autonomous logic of this cell (always true offline)
    //   coop.request(channel, payload) -> sends payload to the server scripts on this channel (CoopChannel). A server
    //                                     script handling the channel decides; otherwise the server relays it to
    //                                     every coop client, the sender included. Offline: delivered locally.
    //                                     The engine's channel coop.hitresult is refused.
    //   coop.getAllies()               -> the allies of the player in the game, wherever they are: a list of { id, name,
    //                                     level, isDead, health, magicka, fatigue, effects }, where health, magicka and
    //                                     fatigue are { current, max } and effects (spells, diseases, curses) a list
    //                                     of { id, timeLeft } (no timeLeft: permanent). If the player turned on the
    //                                     permanent effects of the allies, those of the abilities and worn items
    //                                     come after them, with constant = true. Empty offline, or if the server
    //                                     hides it (config.showAllyStatus).
    // Received messages become the event "CoopMessage" {channel, sender, payload}, sent to the global scripts and
    // to the local player's scripts (sender: account name, "" for the server or offline).
    // The engine's own channel "coop.hitresult" (mwmp/HitResult.hpp) reaches CoopMessage too: mods may read it.
    //
    // Payload: nil, boolean, number, string or a table of these (keys: string, number or boolean), at most
    // MaxPayloadSize bytes once serialized; functions, userdata (game objects, vectors...), cyclic tables and strings
    // holding a zero byte are refused with a Lua error. A string goes on the wire as is (unless it starts with the
    // encoding prefix), so server scripts read plain text; other values are encoded as "lua1:<value>" (see .cpp).
    namespace LuaCoop
    {
        constexpr size_t MaxPayloadSize = 4096;

        sol::table initPackage(const MWLua::Context& context);

        // Turns the messages received since the last call into CoopMessage events. Called by LuaManager::update
        void deliverPending(MWLua::LuaManager& manager);
        // Messages received from the previous server and not delivered yet are dropped
        void reset();


        // Wire format of a payload (exposed for tests). encode throws std::runtime_error on a refused value
        std::string encode(const sol::object& value);
        std::optional<sol::object> decode(sol::state_view lua, const std::string& wire);
    }
}

#endif // OPENMW_MWMP_LUACOOP_HPP
