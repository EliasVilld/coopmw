#ifndef OPENMW_PACKETCOOPCHANNEL_HPP
#define OPENMW_PACKETCOOPCHANNEL_HPP

#include <components/openmw-mp/Packets/Player/PlayerPacket.hpp>

namespace mwmp
{
    // Since protocol 13: message of the coop channel, between a client and the server scripts
    // (BasePlayer::coopChannel).
    // Layout: RakString channel, RakString sender, RakString payload. A field over its bound makes the packet invalid
    // (dropped), never truncated
    class PacketCoopChannel : public PlayerPacket
    {
    public:
        static constexpr std::size_t MaxChannelSize = 64;
        static constexpr std::size_t MaxSenderSize = 128;
        static constexpr std::size_t MaxPayloadSize = 16 * 1024;

        PacketCoopChannel(RakNet::RakPeerInterface *peer);

        void Packet(RakNet::BitStream *newBitstream, bool send) override;
    };
}

#endif //OPENMW_PACKETCOOPCHANNEL_HPP
