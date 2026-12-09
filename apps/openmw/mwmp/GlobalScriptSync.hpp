#ifndef OPENMW_MWMP_GLOBALSCRIPTSYNC_HPP
#define OPENMW_MWMP_GLOBALSCRIPTSYNC_HPP

#include <string_view>

namespace ESM
{
    class RefId;
}

namespace Interpreter
{
    class Context;
}

namespace mwmp
{
    // Global (background) scripts started during the game, such as the wait for a stronghold to be built. The server keeps
    // them with their variables, so that they outlive the session of the player who started them (channel
    // "coop.globalscripts", server side: files/tes3mp/core-scripts/scripts/globalScripts.lua).
    //
    // - Shared script: a single client runs it, every other one has a copy that is running for the scripts and dialogues
    //   that ask, with the same variables, but is never executed. When the client that runs it leaves, the server gives
    //   it to another one.
    // - Personal script: it acts on the player themselves (see isPersonal in the .cpp), or quests are not shared. Each
    //   player runs their own, given back to them when they return.
    // - Neither: the startup scripts and what they start, which every client runs for itself from the beginning.
    namespace GlobalScriptSync
    {
        constexpr const char* Channel = "coop.globalscripts";

        // StartScript is about to start this script
        void onStart(const ESM::RefId& script, const Interpreter::Context& context);

        // False for the copy of a script that another client runs
        bool runsHere(const ESM::RefId& script);

        // Whether this context is a shared script run here, by this client alone (not a startup or personal script,
        // which every client runs)
        bool isShared(const Interpreter::Context& context);

        // After each run of the global scripts: applies what the server sent, then sends what changed
        void onGlobalScriptsRun();

        // For GetPCCell in a shared script, which may be run by a player who has nothing to do with the quest: is any
        // other player in this cell?
        bool isOtherPlayerInCell(const Interpreter::Context& context, std::string_view cellName);

        // Forgets the scripts of the previous server
        void reset();
    }
}

#endif // OPENMW_MWMP_GLOBALSCRIPTSYNC_HPP
