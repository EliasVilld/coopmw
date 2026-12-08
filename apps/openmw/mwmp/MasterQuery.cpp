#include "MasterQuery.hpp"

#include "BackgroundTasks.hpp"

#include <GetTime.h>
#include <RakSleep.h>
#include <components/openmw-mp/NetworkMessages.hpp>
#include <components/openmw-mp/Version.hpp>
#include <components/openmw-mp/TimedLog.hpp>

using namespace RakNet;

namespace mwmp
{

MasterQuery::MasterQuery()
    : mStatus(-1)
{
    mPeer = RakPeerInterface::GetInstance();
    mPmq  = new PacketMasterQuery(mPeer);
    mPmu  = new PacketMasterUpdate(mPeer);

    SocketDescriptor sd;
    mPeer->Startup(8, &sd, 1);
}

MasterQuery::~MasterQuery()
{
    delete mPmq;
    delete mPmu;
    RakPeerInterface::DestroyInstance(mPeer);
}

void MasterQuery::setServer(const std::string& addr, unsigned short port)
{
    mMasterAddr = SystemAddress(addr.c_str(), port);
}

bool MasterQuery::mustGiveUp() const
{
    return BackgroundTasks::isStopping() || RakNet::GetTimeMS() - mStart >= TIMEOUT_MS;
}

bool MasterQuery::answered() const
{
    return mStatus == ID_MASTER_QUERY;
}

std::map<SystemAddress, QueryData> MasterQuery::query()
{
    std::map<SystemAddress, QueryData> result;
    BitStream bs;
    bs.Write((unsigned char)ID_MASTER_QUERY);

    mStatus = -1;
    mStart = RakNet::GetTimeMS();
    int attempts = 3;
    do
    {
        if (connect() == IS_NOT_CONNECTED)
            return result;

        if (mPeer->Send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_MASTER, mMasterAddr, false) == 0)
            return result;

        mPmq->SetServers(&result);
        mStatus = waitForPacket(ID_MASTER_QUERY, &result, nullptr);
        RakSleep(100);
    }
    while (mStatus != ID_MASTER_QUERY && --attempts > 0 && !mustGiveUp());

    mPeer->CloseConnection(mMasterAddr, true);
    return result;
}

std::pair<SystemAddress, QueryData> MasterQuery::update(const SystemAddress& addr)
{
    std::pair<SystemAddress, QueryData> server;
    BitStream bs;
    bs.Write((unsigned char)ID_MASTER_UPDATE);
    bs.Write(addr);

    mStatus = -1;
    mStart = RakNet::GetTimeMS();
    int attempts = 3;
    mPmu->SetServer(&server);
    do
    {
        if (connect() == IS_NOT_CONNECTED)
            return server;

        mPeer->Send(&bs, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_MASTER, mMasterAddr, false);
        mStatus = waitForPacket(ID_MASTER_UPDATE, nullptr, &server);
        RakSleep(100);
    }
    while (mStatus != ID_MASTER_UPDATE && --attempts > 0 && !mustGiveUp());

    mPeer->CloseConnection(mMasterAddr, true);
    return server;
}

ConnectionState MasterQuery::connect()
{
    mPeer->Connect(mMasterAddr.ToString(false), mMasterAddr.GetPort(),
                   TES3MP_MASTERSERVER_PASSW, strlen(TES3MP_MASTERSERVER_PASSW),
                   nullptr, 0, 5, 500);

    while (true)
    {
        // Pump receive to allow RakNet to process the connection handshake
        for (Packet* p = mPeer->Receive(); p; mPeer->DeallocatePacket(p), p = mPeer->Receive())
        {
            unsigned char pid = p->data[0];
            if (pid == ID_CONNECTION_REQUEST_ACCEPTED)
                return IS_CONNECTED;
            if (pid == ID_CONNECTION_ATTEMPT_FAILED || pid == ID_NO_FREE_INCOMING_CONNECTIONS
                || pid == ID_CONNECTION_BANNED || pid == ID_INVALID_PASSWORD
                || pid == ID_INCOMPATIBLE_PROTOCOL_VERSION)
            {
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN,
                    "MasterQuery: master server unreachable (packet %d)", (int)pid);
                return IS_NOT_CONNECTED;
            }
        }

        ConnectionState state = mPeer->GetConnectionState(mMasterAddr);
        switch (state)
        {
            case IS_CONNECTED:
                return IS_CONNECTED;
            case IS_PENDING:
            case IS_CONNECTING:
                break;
            case IS_NOT_CONNECTED:
            case IS_DISCONNECTED:
            case IS_SILENTLY_DISCONNECTING:
            case IS_DISCONNECTING:
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN,
                    "MasterQuery: cannot connect to master server (state %d)", (int)state);
                return IS_NOT_CONNECTED;
        }
        if (mustGiveUp())
            return IS_NOT_CONNECTED;
        RakSleep(50);
    }
}

int MasterQuery::waitForPacket(int waitingPacket,
                                std::map<SystemAddress, QueryData>* servers,
                                std::pair<SystemAddress, QueryData>* single)
{
    Packet* packet;
    int id = -1;
    bool done = false;

    while (!done && !mustGiveUp())
    {
        for (packet = mPeer->Receive(); packet;
             mPeer->DeallocatePacket(packet), packet = mPeer->Receive())
        {
            BitStream data(packet->data, packet->length, false);
            mPmq->SetReadStream(&data);
            mPmu->SetReadStream(&data);

            unsigned char pid = 0;
            data.Read(pid);

            switch (pid)
            {
                case ID_CONNECTION_LOST:
                case ID_DISCONNECTION_NOTIFICATION:
                    done = true;
                    break;
                case ID_MASTER_QUERY:
                    if (waitingPacket == ID_MASTER_QUERY && servers)
                        mPmq->Read();
                    id = pid;
                    done = true;
                    break;
                case ID_MASTER_UPDATE:
                    if (waitingPacket == ID_MASTER_UPDATE && single)
                        mPmu->Read();
                    id = pid;
                    done = true;
                    break;
                case ID_CONNECTION_REQUEST_ACCEPTED:
                    break;
                default:
                    break;
            }
        }
        if (!done)
            RakSleep(50);
    }
    return id;
}

// The IP address of a host name, as RakNet resolves it (blocking); an unknown name is given back as it is
std::string MasterQuery::resolvedHost(const std::string& host)
{
    RakNet::SystemAddress address;
    return address.SetBinaryAddress(host.c_str()) ? address.ToString(false) : host;
}

// Ping all servers in parallel: send all pings at once, collect responses for
// TIMEOUT_MS, return map of "host:port" -> ping_ms (-1 = no response).
std::map<std::string, int> MasterQuery::pingServers(
    const std::vector<std::pair<std::string, unsigned short>>& targets, std::map<std::string, std::string>* answers,
    std::map<std::string, uint64_t>* identities)
{
    static const RakNet::TimeMS TIMEOUT_MS = 2000;

    std::map<std::string, int> results;
    if (targets.empty())
        return results;

    RakNet::SocketDescriptor sd{0, ""};
    RakNet::RakPeerInterface* peer = RakNet::RakPeerInterface::GetInstance();
    peer->Startup(1, &sd, 1);

    // Fire all pings. The answers come from IP addresses: those of the host names are kept to find them back
    std::map<std::string, std::vector<std::string>> waiting; // address answering -> addresses asked
    for (auto& t : targets)
    {
        const std::string asked = t.first + ":" + std::to_string(t.second);
        if (!results.emplace(asked, -1).second)
            continue;
        const std::string host = resolvedHost(t.first);
        std::vector<std::string>& sameServer = waiting[host + ":" + std::to_string(t.second)];
        sameServer.push_back(asked);
        if (sameServer.size() == 1)
            peer->Ping(host.c_str(), t.second, false);
    }

    RakNet::TimeMS start = RakNet::GetTimeMS();
    std::size_t remaining = waiting.size();

    while (remaining > 0 && !BackgroundTasks::isStopping())
    {
        RakNet::TimeMS now = RakNet::GetTimeMS();
        if (now - start >= TIMEOUT_MS)
            break;

        RakNet::Packet* packet = peer->Receive();
        if (!packet)
        {
            RakSleep(10);
            continue;
        }

        if (packet->data[0] == ID_UNCONNECTED_PONG)
        {
            RakNet::BitStream bs(&packet->data[1], packet->length - 1, false);
            RakNet::TimeMS sendTime;
            bs.Read(sendTime);
            int pingMs = (int)(now - sendTime);

            std::string host = packet->systemAddress.ToString(false);
            unsigned short port = packet->systemAddress.GetPort();
            std::string key = host + ":" + std::to_string(port);

            const auto it = waiting.find(key);
            if (it != waiting.end())
            {
                for (const std::string& asked : it->second)
                {
                    results[asked] = pingMs;
                    if (identities != nullptr)
                        (*identities)[asked] = packet->guid.g;
                    if (answers != nullptr) // version answer of our servers (Version.hpp, TES3MP_PING_RESPONSE)
                    {
                        const std::string data(reinterpret_cast<const char*>(packet->data), packet->length);
                        const std::size_t at = data.find("TES3MP|");
                        if (at != std::string::npos)
                            (*answers)[asked] = data.substr(at);
                    }
                }
                waiting.erase(it);
                --remaining;
            }
        }
        peer->DeallocatePacket(packet);
    }

    peer->Shutdown(0);
    RakNet::RakPeerInterface::DestroyInstance(peer);
    return results;
}

bool MasterQuery::queryDetails(const std::string& host, unsigned short port, ServerDetails& details)
{
    static const RakNet::TimeMS TIMEOUT_MS = 2000;
    static const RakNet::TimeMS RESEND_MS = 400;

    RakNet::SocketDescriptor sd{ 0, "" };
    RakNet::RakPeerInterface* peer = RakNet::RakPeerInterface::GetInstance();
    peer->Startup(1, &sd, 1);

    const std::string key = resolvedHost(host) + ":" + std::to_string(port);
    std::vector<std::string> chunks;
    std::vector<bool> received;
    unsigned generation = 0;
    unsigned missing = 1;
    bool known = false;
    bool ok = false;
    bool failed = false;

    auto ask = [&](unsigned page) {
        const std::string request = ServerDetails::request(page);
        peer->AdvertiseSystem(host.c_str(), port, request.c_str(), static_cast<int>(request.size()));
    };
    auto askMissing = [&]() {
        if (!known)
            ask(0);
        else
            for (unsigned i = 0; i < received.size(); ++i)
                if (!received[i])
                    ask(i);
    };

    askMissing();
    const RakNet::TimeMS start = RakNet::GetTimeMS();
    RakNet::TimeMS lastAsk = start;
    while (!ok && !failed && !BackgroundTasks::isStopping() && RakNet::GetTimeMS() - start < TIMEOUT_MS)
    {
        RakNet::Packet* packet = peer->Receive();
        if (packet == nullptr)
        {
            if (RakNet::GetTimeMS() - lastAsk >= RESEND_MS)
            {
                lastAsk = RakNet::GetTimeMS();
                askMissing();
            }
            RakSleep(5);
            continue;
        }
        const std::string from = std::string(packet->systemAddress.ToString(false)) + ":"
            + std::to_string(packet->systemAddress.GetPort());
        unsigned answerGeneration = 0;
        unsigned page = 0;
        unsigned pages = 0;
        std::string chunk;
        if (packet->data[0] == ID_ADVERTISE_SYSTEM && packet->length > 1 && from == key
            && ServerDetails::readPage(std::string(reinterpret_cast<const char*>(packet->data + 1), packet->length - 1),
                answerGeneration, page, pages, chunk))
        {
            // first page, or the details changed on the server: the pages of this generation only
            if (!known || answerGeneration != generation || pages != chunks.size())
            {
                known = true;
                generation = answerGeneration;
                chunks.assign(pages, std::string());
                received.assign(pages, false);
                missing = pages;
                for (unsigned i = 0; i < pages; ++i)
                    if (i != page)
                        ask(i);
                lastAsk = RakNet::GetTimeMS();
            }
            if (!received[page])
            {
                received[page] = true;
                chunks[page] = chunk;
                --missing;
            }
            if (missing == 0)
            {
                std::string data;
                for (const std::string& part : chunks)
                    data += part;
                ok = ServerDetails::generation(data) == generation && details.read(data);
                failed = !ok;
            }
        }
        peer->DeallocatePacket(packet);
    }

    peer->Shutdown(0);
    RakNet::RakPeerInterface::DestroyInstance(peer);
    return ok;
}

} // namespace mwmp
