#ifndef OPENMW_NETWORKING_HPP
#define OPENMW_NETWORKING_HPP

#include <RakPeerInterface.h>
#include <BitStream.h>
#include <string>
#include <vector>

#include <components/openmw-mp/NetworkMessages.hpp>

#include <components/openmw-mp/Controllers/SystemPacketController.hpp>
#include <components/openmw-mp/Controllers/PlayerPacketController.hpp>
#include <components/openmw-mp/Controllers/ActorPacketController.hpp>
#include <components/openmw-mp/Controllers/ObjectPacketController.hpp>
#include <components/openmw-mp/Controllers/WorldstatePacketController.hpp>

#include <components/files/collections.hpp>

#include "LocalSystem.hpp"
#include "ActorList.hpp"
#include "ObjectList.hpp"
#include "Worldstate.hpp"

namespace mwmp
{
    class LocalPlayer;

    class Networking
    {
    public:
        Networking();
        ~Networking();
        void connect(const std::string& ip, unsigned short port, std::vector<std::string> &content, Files::Collections &collections);
        void update();

        SystemPacket *getSystemPacket(RakNet::MessageID id);
        PlayerPacket *getPlayerPacket(RakNet::MessageID id);
        ActorPacket *getActorPacket(RakNet::MessageID id);
        ObjectPacket *getObjectPacket(RakNet::MessageID id);
        WorldstatePacket *getWorldstatePacket(RakNet::MessageID id);

        // T80 (latency): RakNet's average round trip to the server, in ms (transport only, -1 when unknown)
        int averagePing() { return peer != nullptr ? peer->GetAveragePing(serverAddr) : -1; }

        RakNet::SystemAddress serverAddress()
        {
            return serverAddr;
        }

        bool isConnected();
        void disconnect();
        void dropForTest(); // T77 (P123): gym only
        void sendRawForTest(const std::string &bytes); // T108a: gym only, malformed packets
        void setLastError(const std::string& msg) { lastError = msg; }

        // coop 0.52 : mods Lua purement client (.omwscripts). Ils ne font pas partie de la liste de fichiers verifiee
        // par le serveur (TES3MP 0.8.1 n'a pas de scripts Lua cote client) ; le serveur les autorise ou non par le
        // reglage "allow client-only mods" de config.gameSettings (autorises s'il ne l'envoie pas)
        static constexpr const char* CLIENT_ONLY_MODS_SETTING = "allow client-only mods";
        const std::vector<std::string>& getClientOnlyMods() const { return clientOnlyMods; }
        void applyClientOnlyModsPolicy(bool allowed);
        void updateClientOnlyModsRefusal();
        const std::string& getLastError() const { return lastError; }

        LocalSystem *getLocalSystem();
        LocalPlayer *getLocalPlayer();
        ActorList *getActorList();
        ObjectList *getObjectList();
        Worldstate *getWorldstate();

    private:
        bool connected;
        std::string lastError;
        std::vector<std::string> clientOnlyMods;
        bool clientOnlyModsPolicyApplied = false;
        bool clientOnlyModsRefusalShown = false;
        std::vector<std::vector<unsigned char>> pendingPackets;
        RakNet::RakPeerInterface *peer;
        RakNet::SystemAddress serverAddr;
        RakNet::BitStream bsOut;

        SystemPacketController systemPacketController;
        PlayerPacketController playerPacketController;
        ActorPacketController actorPacketController;
        ObjectPacketController objectPacketController;
        WorldstatePacketController worldstatePacketController;

        ActorList actorList;
        ObjectList objectList;
        Worldstate worldstate;

        void receiveMessage(RakNet::Packet *packet);

        void preInit(std::vector<std::string> &content, Files::Collections &collections);
    };
}


#endif //OPENMW_NETWORKING_HPP
