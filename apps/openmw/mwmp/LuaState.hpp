#ifndef OPENMW_MWMP_LUASTATE_HPP
#define OPENMW_MWMP_LUASTATE_HPP

#include <string>
#include <unordered_map>

#include <components/esm3/refnum.hpp>
#include <components/esm/luascripts.hpp>

namespace MWLua
{
    class LuaManager;
}

namespace mwmp
{
    // P113: onSave/onLoad state of the Lua mods kept online. There is no saved game online, so this client captures
    // the state itself (ScriptsContainer::save, which calls onSave) every few seconds and restores it once logged in
    // (through the engine's own script reload, which calls onLoad). Server side: coop/serveur/custom/coopluastate.lua
    // on the coop channel "lua.state" (no protocol change).
    // - PLAYER scripts: personal state (settings, pins, marks), kept in a file on this machine, per server and
    //   character; the scripts listed by the server (luaStateServerScripts: game progression) are kept by the server.
    // - GLOBAL scripts: shared game state, kept by the server, sent by the host only (chosen by the server).
    // Built-in scripts (scripts/omw/) and scripts of other objects are not kept. Scripts are stored by path, so a
    // change of the mod list does not mix them up.
    class LuaState
    {
    public:
        // Called every frame by LuaManager::synchronizedUpdate (main thread, Lua worker stopped)
        static void synchronizedUpdate(MWLua::LuaManager& lua);

        // Called by LuaManager::reloadAllScriptsImpl with the data it is about to reload: replaces the data of the
        // restored scripts (no change when no restoration is pending)
        static void beforeReload(MWLua::LuaManager& lua, ESM::LuaScripts& global,
            std::unordered_map<ESM::RefNum, ESM::LuaScripts>& local);

        // Back to the server browser: forgets the state of the previous server
        // T77 (T64-2): last local capture of the personal state when leaving the server; returns what was done
        static std::string finalCapture(MWLua::LuaManager& lua);

        static void reset();

        // T98 (P153): true from the connection until the kept state is restored (or nothing was kept): the Lua updates
        // (onUpdate, onFrame, timers, events, engine handlers) wait, so a mod never runs without its state, as in a
        // loaded game where onLoad comes before any update. Read by LuaManager::update (Lua worker thread).
        static bool holdUpdates();
        // Same, evaluated now: called by LuaManager::synchronizedUpdate before onFrame (main thread), so that the
        // first frame of the game waits too
        static bool holdFrame();
    };
}

#endif // OPENMW_MWMP_LUASTATE_HPP
