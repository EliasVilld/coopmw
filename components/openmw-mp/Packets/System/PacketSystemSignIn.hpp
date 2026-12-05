#ifndef OPENMW_PACKETSYSTEMSIGNIN_HPP
#define OPENMW_PACKETSYSTEMSIGNIN_HPP

#include <components/openmw-mp/Packets/System/SystemPacket.hpp>

namespace mwmp
{
    // Since protocol 15: character sign-in before the world loads (BaseSystem::SignIn), both ways
    class PacketSystemSignIn : public SystemPacket
    {
    public:
        PacketSystemSignIn(RakNet::RakPeerInterface *peer);

        virtual void Packet(RakNet::BitStream *newBitstream, bool send);

        const static uint32_t maxSaltLength = 128;
        const static uint32_t maxNonceLength = 128;
        const static uint32_t maxMessageLength = 512;
        const static uint32_t maxProofLength = 128;
    };
}

#endif //OPENMW_PACKETSYSTEMSIGNIN_HPP
