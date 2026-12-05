#include "RakPeerInterface.h"
using namespace RakNet;

#include <atomic>
#include <chrono>
#include <random>

// tes3mp change (coop 0.52): the identifier must differ between processes on the same machine. It was derived from
// GetTimeUS(), which counts from the first call in the process, with only 8 bits of sleep jitter added: a client
// started on the server's machine often got the server's own GUID, and the server then sent its handshake request
// to itself (loopback) and kicked the client. Mix an OS random source with the wall clock instead.
uint64_t RakPeerInterface::Get64BitUniqueRandomNumber(void)
{
    static std::atomic<uint64_t> counter{0};
    uint64_t g = 0;
    try
    {
        std::random_device device;
        g = (static_cast<uint64_t>(device()) << 32) ^ static_cast<uint64_t>(device());
    }
    catch (...)
    {
        // no entropy source on this platform: the wall clock and the counter below still differ between processes
    }
    g ^= static_cast<uint64_t>(std::chrono::system_clock::now().time_since_epoch().count());
    g ^= (++counter) * 0x9E3779B97F4A7C15ull;
    // all bits set is UNASSIGNED_CRABNET_GUID
    if (g == static_cast<uint64_t>(-1))
        g ^= 1;
    return g;
}
