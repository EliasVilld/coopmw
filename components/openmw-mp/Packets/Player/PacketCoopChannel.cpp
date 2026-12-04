#include "PacketCoopChannel.hpp"
#include <components/openmw-mp/NetworkMessages.hpp>

using namespace mwmp;

PacketCoopChannel::PacketCoopChannel(RakNet::RakPeerInterface *peer) : PlayerPacket(peer)
{
    packetID = ID_COOP_CHANNEL;
    orderChannel = CHANNEL_SYSTEM;
}

void PacketCoopChannel::Packet(RakNet::BitStream *newBitstream, bool send)
{
    PlayerPacket::Packet(newBitstream, send);

    BasePlayer::CoopChannelMessage &message = player->coopChannel;
    // One byte over each bound is read, so that an oversized field is seen and the packet dropped
    RW(message.channel, send, false, MaxChannelSize + 1);
    RW(message.sender, send, false, MaxSenderSize + 1);
    RW(message.payload, send, false, MaxPayloadSize + 1);

    if (!send && (message.channel.empty() || message.channel.size() > MaxChannelSize
        || message.sender.size() > MaxSenderSize || message.payload.size() > MaxPayloadSize))
        packetValid = false;
}
