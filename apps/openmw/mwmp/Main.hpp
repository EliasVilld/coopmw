#ifndef OPENMW_MWMP_MAIN
#define OPENMW_MWMP_MAIN

#include "../mwworld/ptr.hpp"
#include <boost/program_options.hpp>
#include <filesystem>
#include <components/files/collections.hpp>
#include "ContentAdjust.hpp"

namespace MWLua
{
    class LuaManager;
}

namespace mwmp
{
    class GuiController;
    class CellController;
    class LocalSystem;
    class LocalPlayer;
    class Networking;

    class Main
    {
    public:
        Main();
        ~Main();

        static void optionsDesc(boost::program_options::options_description *desc);
        // userConfigPath: config dir resolved by the engine (respects --config / --replace=config)
        static void configure(const boost::program_options::variables_map &variables,
            const std::filesystem::path &userConfigPath);
        // Use instead of a fresh Files::ConfigurationManager, which ignores --config and falls
        // back to the default user folder (Documents\My Games\TES3MP-0.52).
        static std::filesystem::path getUserConfigPath();
        static bool init(std::vector<std::string> &content, Files::Collections &collections);
        static void postInit();
        static bool isInitialized();
        static bool isConnected();
        static const std::string &getAddress();
        static void destroy();
        static const Main &get();
        static void frame(float dt);
        // Latency: the local player's attack or cast prepared by this frame's mechanics leaves in this frame
        static void flushFrameSends();

        // Deferred connect: called by in-game server browser after init()
        static bool connectTo(const std::string &host, unsigned short port, const std::string &password = ""); // typed in the browser, empty: the configured one
        // The same without waiting: startConnectTo, then stepConnecting at each frame until it is no longer Pending.
        // Joined: in the game; Retry: the password is asked again (retrySignIn or startRetrySignIn); Failed: the
        // error is the networking's last one (none when cancelled)
        enum class ConnectProgress { Pending, Joined, Retry, Failed };
        // resolvedIp: the IP address of the host, when already looked up
        static void startConnectTo(const std::string &host, unsigned short port, const std::string &password = "",
            const std::string &resolvedIp = "");
        static ConnectProgress stepConnecting();
        static void cancelConnecting();
        static bool isConnecting();
        static bool hasServerPassword(); // one configured (command line or settings)
        // Character sign-in of the next connectTo (name, create or resume, password hashed at once)
        static void setSignIn(const std::string &name, uint8_t intent, const std::string &password);
        static void setSignInHash(const std::string &name, uint8_t intent, const std::string &hash);
        // After "Wrong password": another try on the connection kept open by connectTo
        static bool retrySignIn(const std::string &password);
        static bool startRetrySignIn(const std::string &password); // ended by stepConnecting; false: nothing to retry
        static bool isSignInRetry();
        // Signed in on the server: the name proposed when a character is named, first the account's name
        static void suggestCharacterName(std::string &name);
        static bool isNewGamePending();
        static void clearNewGamePending();
        static bool isPostInitDone();
        static bool isPendingReturnToBrowser();
        static void clearPendingReturnToBrowser();
        // Leaves the server from the main loop; showBrowser false: the main menu alone (pause menu's Back to menu)
        static void requestReturnToBrowser(bool showBrowser = true);
        // After the return: the server browser over the main menu, unless the main menu alone was asked for
        static void showAfterReturn();
        // Back to the server browser, before the world is cleaned up: forgets everything of the previous server
        static void resetCoopState();
        // The one way out of a server (return to the browser, ESC "New game", kick, lost connection, quit):
        // final local capture of the Lua mod state, then the disconnection if still connected. Called by the
        // engine's main loop while Lua is idle, before resetCoopState
        static void leaveServer(MWLua::LuaManager& lua, const char* why);

        static bool isValidPacketScript(std::string scriptId);
        static bool isValidPacketGlobal(std::string globalId);

        static std::string getResDir();

        Networking *getNetworking() const;
        LocalSystem *getLocalSystem() const;
        LocalPlayer *getLocalPlayer() const;
        GuiController *getGuiController() const;
        CellController *getCellController() const;

        void updateWorld(float dt) const;

    private:
        static std::string resourceDir;
        static std::filesystem::path sUserConfigPath;
        static std::string address;
        static std::string serverPassword;
        static std::vector<std::string> sContentFiles;
        static Files::Collections sFileCollections;
        static bool sNewGamePending;
        static bool sPendingReturnToBrowser;
        static bool sReturnShowsBrowser;
        // Command line: --character, --character-password, --new-character sign in at start with --connect.
        // Without a character, or refused, the browser opens on the Character window for that server
        static std::string sCharacterName;
        static std::string sCharacterPassword;
        static bool sNewCharacter;
        static bool sServerPasswordGiven;
        static std::string sStartupAddress;
        static std::string sStartupMessage;
        static ContentAdjust::SignIn sRelaunchSignIn; // of the game that started this one, for the first join
        static void openStartupCharacterWindow();
        Main (const Main&);
        ///< not implemented
        Main& operator= (const Main&);
        ///< not implemented
        static Main *pMain;
        Networking *mNetworking;
        LocalSystem *mLocalSystem;
        LocalPlayer *mLocalPlayer;

        GuiController *mGuiController;
        CellController *mCellController;

        std::string server;
        unsigned short port;
        bool mPostInitDone;
        bool mWorldInitDone;
    };
}

#endif //OPENMW_MWMP_MAIN
