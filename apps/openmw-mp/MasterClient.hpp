#ifndef OPENMW_MASTERCLIENT_HPP
#define OPENMW_MASTERCLIENT_HPP

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <string>
#include <mutex>
#include <thread>
#include <vector>
#include <components/openmw-mp/Master/MasterData.hpp>
#include <RakString.h>
#include <components/openmw-mp/Master/PacketMasterAnnounce.hpp>

class MasterClient
{
public:
    static const unsigned int step_rate = 1000;
    static const unsigned int min_rate = 1000;
    static const unsigned int max_rate = 60000;
public:
    MasterClient(RakNet::RakPeerInterface *peer, std::string queryAddr, unsigned short queryPort);
    void SetPlayers(unsigned pl);
    void SetPlayerNames(const std::vector<std::string> &names);
    void SetMaxPlayers(unsigned pl);
    void SetHostname(std::string hostname);
    void SetModname(std::string hostname);
    void SetRuleString(std::string key, std::string value);
    void SetRuleValue(std::string key, double value);
    void PushPlugin(Plugin plugin);

    bool Process(RakNet::Packet *packet);
    void Start();
    void Stop();
    void SetUpdateRate(unsigned int rate);

private:
    void Send(mwmp::PacketMasterAnnounce::Func func);
    void Thread();
    // Waits in the thread; false at once when it has to stop
    bool wait(std::chrono::milliseconds duration);
private:
    RakNet::SystemAddress masterServer;
    RakNet::RakPeerInterface *peer;
    QueryData queryData;
    unsigned int timeout;
    static std::atomic<bool> sRun;
    std::mutex mutexData;
    std::mutex mutexRun;
    std::condition_variable stopped;
    std::thread thrQuery;
    mwmp::PacketMasterAnnounce pma;
    RakNet::BitStream writeStream;
    std::atomic<bool> updated;
};


#endif //OPENMW_MASTERCLIENT_HPP
