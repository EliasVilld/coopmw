#ifndef OPENMW_MWMP_HITRESULT_HPP
#define OPENMW_MWMP_HITRESULT_HPP

#include <string>

#include <sol/forward.hpp>

#include "../mwmechanics/damagesourcetype.hpp"

namespace MWLua
{
    class LuaManager;
}

namespace MWWorld
{
    class Ptr;
}

namespace mwmp
{
    // D4 (T80): the result of a hit, computed once by the client that simulates the victim (its Lua default hit
    // handler, scripts/omw/combat/local.lua) and sent by it alone on the reserved channel "coop.hitresult"
    // (scripts/omw/coop/hitresult.lua, server: coopchannel.lua relays it to every other coop client). Each other client
    // replays the audible and visible part once on its copy of the victim: the Lua event CoopHitResult on an actor copy
    // (scripts/omw/coop/hitfeedback.lua), the same rules in C++ on a remote player (no local scripts). It replaces the
    // cosmetic replays of P77 (attacker) and P78 (third client), which used the raw damage and knew no armor piece.
    namespace HitResult
    {
        constexpr const char* Channel = "coop.hitresult";

        // Adds openmw.coop._sendHitResult(actor, result), internal to scripts/omw/coop/hitresult.lua: false offline or
        // when this client only holds a copy of the actor (a copy never sends)
        void addToApi(sol::table& api, MWLua::LuaManager* manager);

        // User decision (03/12, T80): the local player's hit on a copy plays the generic "Health Damage" sound at once,
        // only when it is sure to be right (health damage, and no block possible: ranged, no shield, victim knocked
        // down or paralyzed, or attacker clearly outside the shield angle). The hit result of that hit then skips it
        // (field "predicted"); armor sound, blood and recovery still come from the victim. Called on redirection
        void predict(const MWWorld::Ptr& attacker, const MWWorld::Ptr& victim, bool successful, float damage,
            bool isHealth, MWMechanics::DamageSourceType sourceType);

        // T80 (latency): the hit results sent during the Lua update leave right after it, in the same frame (engine.cpp,
        // after LuaWorker::finishUpdate), instead of waiting for the delayed actions of the next frame
        void flush();

        // A message received on Channel (main thread, inside the Lua protected call of LuaCoop::deliverPending)
        void apply(MWLua::LuaManager& manager, sol::state_view lua, const std::string& sender, const sol::object& payload);
    }
}

#endif // OPENMW_MWMP_HITRESULT_HPP
