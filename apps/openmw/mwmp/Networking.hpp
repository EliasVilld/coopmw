#ifndef OPENMW_NETWORKING_HPP
#define OPENMW_NETWORKING_HPP

#include <RakPeerInterface.h>
#include <BitStream.h>
#include <chrono>
#include <string>
#include <vector>

#include <components/openmw-mp/NetworkMessages.hpp>
#include <components/openmw-mp/RequiredMods.hpp>

#include <components/openmw-mp/Controllers/SystemPacketController.hpp>
#include <components/openmw-mp/Controllers/PlayerPacketController.hpp>
#include <components/openmw-mp/Controllers/ActorPacketController.hpp>
#include <components/openmw-mp/Controllers/ObjectPacketController.hpp>
#include <components/openmw-mp/Controllers/WorldstatePacketController.hpp>

#include <components/files/collections.hpp>

#include "DataFilesCheck.hpp"
#include "LocalSystem.hpp"
#include "ActorList.hpp"
#include "ObjectList.hpp"
#include "Worldstate.hpp"

namespace mwmp
{
    class LocalPlayer;

    // CRC32 of an .omwscripts file and of the scripts it declares, whose paths are added to scripts
    uint32_t luaFileChecksum(const std::filesystem::path &file, const Files::Collections &collections,
        std::vector<std::string> &scripts);

    class Networking
    {
    public:
        Networking();
        ~Networking();
        // Connection in steps (connection, data files, sign-in): startConnect, then stepConnect at each frame until
        // isConnecting() is false; the result is read as after connect(). connect() waits for the end (--connect).
        // content and collections are kept until the end
        // ip: a host name or an IP address; resolvedIp: the IP address of that name, else looked up, which waits
        void connect(const std::string& ip, unsigned short port, std::vector<std::string> &content, Files::Collections &collections);
        void startConnect(const std::string& ip, unsigned short port, std::vector<std::string> &content, Files::Collections &collections,
            const std::string& resolvedIp = "");
        void stepConnect(); // never waits
        void cancelConnect(); // the connection under way is closed, without error
        bool isConnecting() const { return connectStep != ConnectStep::Idle; }
        void update();

        SystemPacket *getSystemPacket(RakNet::MessageID id);
        PlayerPacket *getPlayerPacket(RakNet::MessageID id);
        ActorPacket *getActorPacket(RakNet::MessageID id);
        ObjectPacket *getObjectPacket(RakNet::MessageID id);
        WorldstatePacket *getWorldstatePacket(RakNet::MessageID id);

        // Latency: RakNet's average round trip to the server, in ms (transport only, -1 when unknown)
        int averagePing() { return peer != nullptr ? peer->GetAveragePing(serverAddr) : -1; }

        RakNet::SystemAddress serverAddress()
        {
            return serverAddr;
        }

        bool isConnected(); // false until the connection under way is done
        void disconnect();
        void dropForTest(); // test client only
        void sendRawForTest(const std::string &bytes); // test client only, malformed packets
        void setLastError(const std::string& msg) { lastError = msg; }

        // Purely client-side Lua mods (.omwscripts). They are not part of the file list checked by the server
        // (TES3MP 0.8.1 has no client-side Lua scripts); the server allows them or not with the setting
        // "allow client-only mods" of config.gameSettings (allowed if it does not send it)
        static constexpr const char* CLIENT_ONLY_MODS_SETTING = "allow client-only mods";
        const std::vector<std::string>& getClientOnlyMods() const { return clientOnlyMods; }
        void applyClientOnlyModsPolicy(bool allowed);
        void updateClientOnlyModsRefusal();
        const std::string& getLastError() const { return lastError; }

        // Required mods of the server, received before the sign-in (kept until the next connection), and what this
        // client lacked when the server refused it for them (empty otherwise)
        const RequiredModList& getRequiredMods() const { return requiredMods; }
        const std::vector<RequiredModProblem>& getRequiredModProblems() const { return requiredModProblems; }
        void clearRequiredModProblems() { requiredModProblems.clear(); }
        // Code and first words of a refusal for missing required mods (CONNECTION_ERRORS)
        static constexpr const char* REQUIRED_MODS_REFUSAL = "Required mods missing";
        // What differed when the server refused the data files of this client (no problem otherwise), and the first words
        // of the two errors
        const DataFilesRefusal& getDataFilesRefusal() const { return dataFilesRefusal; }
        // Of the last join, empty or null before it
        const std::string& getJoinedAddress() const { return joinedAddress; }
        const std::vector<std::string>* getConnectContent() const { return connectContent; }
        const Files::Collections* getConnectCollections() const { return connectCollections; }
        const PacketPreInit::PluginContainer& getOwnDataFiles() const { return preInitChecksums; }
        static constexpr const char* DATA_FILES_REFUSAL = "Data files mismatch";
        static constexpr const char* GAME_LANGUAGE_REFUSAL = "Game language mismatch";
        // Errors made by the client, in English (logs, error codes); translated where they are shown
        static constexpr const char* CLIENT_ONLY_MODS_REFUSAL = "Connection refused: this server does not allow client-only mods (";
        static constexpr const char* NO_SIGN_IN_ANSWER = "No answer from the server to the sign-in.";
        static constexpr const char* DISCONNECTED_WHILE_CONNECTING = "Disconnected during connection attempt.";
        static constexpr const char* SERVER_REFUSED = "The server refused the connection.";
        static constexpr const char* SERVER_CLOSED = "The server closed the connection.";
        static constexpr const char* SERVER_LOST = "The connection to the server was lost.";
        // The server's version, VERSION_REFUSAL_CLIENT, the client's version, VERSION_REFUSAL_END
        static constexpr const char* VERSION_REFUSAL = "Version mismatch: the server runs ";
        static constexpr const char* VERSION_REFUSAL_CLIENT = ", your client runs ";
        static constexpr const char* VERSION_REFUSAL_END = ".\nClient and server must run the same version.";
        // The client's version and ")." following
        static constexpr const char* VERSION_UNKNOWN_REFUSAL
            = "Version mismatch: the server refused the version of your client (";
        // The client's version and "." following
        static constexpr const char* NOT_COOP_SERVER_REFUSAL
            = "Connection refused: this server is not a CoopMW server (TES3MP 0.8.1 or another build). Your client runs ";
        // First words of the server's refusal of a new character over its limit of accounts per address, the limit
        // and ")." following (server scripts); translated where it is shown
        static constexpr const char* ACCOUNT_LIMIT_REFUSAL
            = "Too many characters created from your address on this server (at most ";

        // Character sign-in before the world loads (intent other than legacy), on the connection just opened.
        // Retry: the server asks the password again (getLastError() tells why), the connection stays open
        enum class SignInState { None, Accepted, Retry, Failed };
        SignInState getSignInState() const { return signInState; }
        // With the password set again in LocalSystem: the sign-in step again, ended by stepConnect; false when there
        // is nothing to retry
        bool startRetrySignIn();
        bool retrySignIn(); // the same, waiting for the end (test client); false unless accepted
        static constexpr const char* NO_ANSWER = "No answer from the server.";

        LocalSystem *getLocalSystem();
        LocalPlayer *getLocalPlayer();
        ActorList *getActorList();
        ObjectList *getObjectList();
        Worldstate *getWorldstate();

    private:
        bool connected;
        std::string lastError;
        std::vector<std::string> clientOnlyMods;
        RequiredModList requiredMods;
        std::vector<RequiredModProblem> requiredModProblems;
        DataFilesRefusal dataFilesRefusal;
        bool clientOnlyModsPolicyApplied = false;
        bool clientOnlyModsRefusalShown = false;
        std::vector<std::vector<unsigned char>> pendingPackets;
        // Received while the ones above, older, are still replayed
        std::vector<std::vector<unsigned char>> heldPackets;
        void receiveMessage(std::vector<unsigned char>& data);
        RakNet::RakPeerInterface *peer;
        RakNet::SystemAddress serverAddr;
        std::string joinedAddress; // host:port as the player gave it (serverAddr: its IP address)
        RakNet::BitStream bsOut;

        SystemPacketController systemPacketController;
        PlayerPacketController playerPacketController;
        ActorPacketController actorPacketController;
        ObjectPacketController objectPacketController;
        WorldstatePacketController worldstatePacketController;

        // The lists a packet is sent from. A received packet has lists of its own: applying it can send others.
        ActorList actorList;
        ObjectList objectList;
        ActorList receivedActorList;
        ObjectList receivedObjectList;
        Worldstate worldstate;

        void receiveMessage(RakNet::Packet *packet);

        enum class ConnectStep { Idle, Connecting, PreInit, SignIn };
        ConnectStep connectStep = ConnectStep::Idle;
        std::chrono::steady_clock::time_point connectStart; // of the attempt (retries of ID_ALREADY_CONNECTED)
        std::chrono::steady_clock::time_point stepDeadline;
        std::chrono::steady_clock::time_point retryAt; // next attempt after ID_ALREADY_CONNECTED (none if epoch)
        RakNet::SystemAddress connectTarget;
        std::string connectPassword;
        std::vector<std::string> *connectContent = nullptr;
        Files::Collections *connectCollections = nullptr;
        bool startAttempt();
        void stepConnecting();
        void endConnect(const std::string &error); // error empty: on to the next step

        // Data files sent, then the server's answer, then what it says
        PacketPreInit::PluginContainer preInitChecksums;
        std::vector<LoadedFile> preInitLuaFiles;
        std::vector<std::pair<std::string, std::vector<std::string>>> preInitLuaScripts;
        void sendPreInit(std::vector<std::string> &content, Files::Collections &collections);
        void stepPreInit();
        void endPreInit(const PacketPreInit::PluginContainer &checksumsResponse);
        bool checkPreInitAnswer(const PacketPreInit::PluginContainer &checksumsResponse); // false: refused
        void findLanguageMismatch(const PacketPreInit::PluginContainer &serverFiles, const Files::Collections &collections);

        SignInState signInState = SignInState::None;
        std::string signInSalt;
        std::string signInNonce;
        void startSignIn();
        void stepSignIn(); // until accepted, asked again, refused or closed
        void sendSignInProof();
        void bufferPostPreInitPackets();
    };
}


#endif //OPENMW_NETWORKING_HPP
