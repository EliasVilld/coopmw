#ifndef OPENMW_MWMP_WORLDSTARTUP_HPP
#define OPENMW_MWMP_WORLDSTARTUP_HPP

namespace mwmp
{
    // Startup scripts of a new world: single player runs them once when a game begins (those of the content files, and
    // Morrowind's own "Startup", which disables the actors and objects that quests bring in later). A client runs those of
    // the content files before it is logged in, so nothing of it reaches the server. The server asks one player, once
    // per new world (channel "coop.startup": names of other scripts, one per line), to run them all again while logged
    // in, and gets "done" when they have run.
    // Server side: files/tes3mp/core-scripts/scripts/worldStartup.lua
    namespace WorldStartup
    {
        constexpr const char* Channel = "coop.startup";

        // After each run of the global scripts: starts what the server asked for, then tells it that the scripts have run
        void onGlobalScriptsRun();

        // Forgets a request of the previous server
        void reset();
    }
}

#endif // OPENMW_MWMP_WORLDSTARTUP_HPP
