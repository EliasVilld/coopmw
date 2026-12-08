#ifndef OPENMW_NETWORKING_HPP
#define OPENMW_NETWORKING_HPP

#include <components/openmw-mp/Controllers/SystemPacketController.hpp>
#include <components/openmw-mp/Controllers/PlayerPacketController.hpp>
#include <components/openmw-mp/Controllers/ActorPacketController.hpp>
#include <components/openmw-mp/Controllers/ObjectPacketController.hpp>
#include <components/openmw-mp/Controllers/WorldstatePacketController.hpp>
#include <components/openmw-mp/Packets/PacketPreInit.hpp>
#include <map>
#include "Player.hpp"

class MasterClient;
namespace  mwmp
{
    class ControlChannel;

    class Networking
    {
    public:
        Networking(RakNet::RakPeerInterface *peer);
        ~Networking();

        void newPlayer(RakNet::RakNetGUID guid);
        void disconnectPlayer(RakNet::RakNetGUID guid);
        void kickPlayer(RakNet::RakNetGUID guid, bool sendNotification = true);

        // Character sign-in before the world loads (BaseSystem::SignIn), driven by the server scripts
        void sendSignInChallenge(Player *player, const std::string &salt, const std::string &message);
        void acceptSignIn(Player *player);
        void refuseConnection(Player *player, const std::string &reason);
        // Tells a player why their connection is about to be closed; the first reason given is the one they see
        void sendRefusal(Player *player, const std::string &reason);
        void sendRefusalToAll(const std::string &reason);
        
        void banAddress(const char *ipAddress);
        void unbanAddress(const char *ipAddress);
        RakNet::SystemAddress getSystemAddress(RakNet::RakNetGUID guid);

        void processSystemPacket(RakNet::Packet *packet);
        void processPlayerPacket(RakNet::Packet *packet);
        void processActorPacket(RakNet::Packet *packet);
        void processObjectPacket(RakNet::Packet *packet);
        void processWorldstatePacket(RakNet::Packet *packet);
        void update(RakNet::Packet *packet, RakNet::BitStream &bsIn);

        unsigned short numberOfConnections() const;
        unsigned int maxConnections() const;
        void setMaxConnections(unsigned int count); // new connections beyond it get "server full"
        int getAvgPing(RakNet::AddressOrGUID) const;
        unsigned short getPort() const;

        int mainLoop();
        // Polled by mainLoop, may be null
        void setControlChannel(ControlChannel *channel);
        ControlChannel *getControlChannel() const;

        void stopServer(int code);

        SystemPacketController *getSystemPacketController() const;
        PlayerPacketController *getPlayerPacketController() const;
        ActorPacketController *getActorPacketController() const;
        ObjectPacketController *getObjectPacketController() const;
        WorldstatePacketController *getWorldstatePacketController() const;

        BaseActorList *getReceivedActorList();
        BaseObjectList *getReceivedObjectList();
        BaseWorldstate *getReceivedWorldstate();

        int getCurrentMpNum();
        void setCurrentMpNum(int value);
        int incrementMpNum();

        bool getDataFileEnforcementState();
        void setDataFileEnforcementState(bool state);

        bool getScriptErrorIgnoringState();
        void setScriptErrorIgnoringState(bool state);

        MasterClient *getMasterClient();
        void InitQuery(std::string queryAddr, unsigned short queryPort);
        void setServerPassword(std::string passw) noexcept;
        bool isPassworded() const;

        static const Networking &get();
        static Networking *getPtr();

        void postInit();

        // tes3mp change (coop 0.52): answer to unconnected pings (server browser), built again when one of its
        // values changes:
        // "TES3MP|<version>|<protocol>|<maxPlayers>|<passworded>|<players>|<descriptionLength>|<description>|<name>"
        void setPingName(const std::string &name);
        void setDescription(const std::string &description);
        void updatePingResponse();
        // tes3mp change (coop 0.52): details asked by the server browser without a connection (ServerDetails):
        // players online, whole description, game mode and rules, answered one page at a time
        void setGameMode(const std::string &gameMode);
        void setRule(const std::string &key, const std::string &value);
        void answerDetailsRequest(RakNet::Packet *packet);

        PacketPreInit::PluginContainer &getSamples();
        // Mods every player must load, checked before the sign-in (set by the server scripts)
        RequiredModList &getRequiredMods();
        // CRC32 of each Lua content file of the last client that sent it (lower case name): the host may require it
        std::map<std::string, uint32_t> &getSeenLuaFiles();
    private:
        void announceGameLanguage();
        bool preInit(RakNet::Packet *packet, RakNet::BitStream &bsIn);
        std::string serverPassword;
        std::string pingName;
        std::string pingDescription;
        std::string pingResponse;
        std::string description;
        std::string gameMode;
        std::vector<std::pair<std::string, std::string>> rules;
        static Networking *sThis;

        RakNet::RakPeerInterface *peer;
        RakNet::BitStream bsOut;
        TPlayers *players;
        MasterClient *mclient;
        std::chrono::steady_clock::time_point nextMasterUpdate;
        void updateMasterClient();
        ControlChannel *controlChannel = nullptr;

        BaseSystem baseSystem;
        BaseActorList baseActorList;
        BaseObjectList baseObjectList;
        BaseWorldstate baseWorldstate;

        SystemPacketController *systemPacketController;
        PlayerPacketController *playerPacketController;
        ActorPacketController *actorPacketController;
        ObjectPacketController *objectPacketController;
        WorldstatePacketController *worldstatePacketController;

        bool running;
        int exitCode;
        PacketPreInit::PluginContainer samples;
        RequiredModList requiredMods;
        std::map<std::string, uint32_t> seenLuaFiles;
    };
}


#endif //OPENMW_NETWORKING_HPP
