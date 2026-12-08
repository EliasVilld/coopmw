#ifndef OPENMW_MASTERQUERY_HPP
#define OPENMW_MASTERQUERY_HPP

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include <RakNetTime.h>
#include <RakPeerInterface.h>
#include <components/openmw-mp/Master/MasterData.hpp>
#include <components/openmw-mp/Master/PacketMasterQuery.hpp>
#include <components/openmw-mp/Master/PacketMasterUpdate.hpp>
#include <components/openmw-mp/Master/ServerDetails.hpp>

namespace mwmp
{
    // Qt-free mirror of apps/browser/netutils/QueryClient, for use in-game.
    class MasterQuery
    {
    public:
        MasterQuery();
        ~MasterQuery();

        void setServer(const std::string& addr, unsigned short port);

        // Returns map of address -> QueryData for all servers on the master.
        // Blocking – run from a background thread.
        std::map<RakNet::SystemAddress, QueryData> query();

        // Fetch updated details for a single server (player list etc.).
        std::pair<RakNet::SystemAddress, QueryData> update(const RakNet::SystemAddress& addr);

        // The IP address of a host name (blocking); an unknown name is given back as it is
        static std::string resolvedHost(const std::string& host);

        // Ping all servers in parallel. Returns map of "host:port" -> ms (-1 = no response).
        // answers, when given, receives the "TES3MP|<version>|<protocol>" answer of each server that sent one
        // identities, when given, receives the number each server running gave itself: two addresses, one server
        static std::map<std::string, int> pingServers(
            const std::vector<std::pair<std::string, unsigned short>>& targets,
            std::map<std::string, std::string>* answers = nullptr,
            std::map<std::string, uint64_t>* identities = nullptr);

        // Details of one of our servers, asked without a connection (ServerDetails), every page within 2 s.
        // Blocking - run from a background thread. False: no answer (not one of ours, offline) or malformed.
        static bool queryDetails(const std::string& host, unsigned short port, ServerDetails& details);

        // Time left to query() and update(), whatever the master server does
        static constexpr RakNet::TimeMS TIMEOUT_MS = 10000;

        int status() const { return mStatus; }
        bool answered() const; // the master server sent its list

    private:
        bool mustGiveUp() const; // out of time, or the game is closing
        RakNet::ConnectionState connect();
        int waitForPacket(int waitingPacket,
                          std::map<RakNet::SystemAddress, QueryData>* servers,
                          std::pair<RakNet::SystemAddress, QueryData>* single);

        RakNet::RakPeerInterface* mPeer;
        RakNet::SystemAddress     mMasterAddr;
        PacketMasterQuery*        mPmq;
        PacketMasterUpdate*       mPmu;
        int                       mStatus;
        RakNet::TimeMS            mStart = 0;
    };
}

#endif // OPENMW_MASTERQUERY_HPP
