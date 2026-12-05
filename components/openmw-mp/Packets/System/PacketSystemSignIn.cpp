#include <components/openmw-mp/NetworkMessages.hpp>
#include "PacketSystemSignIn.hpp"

using namespace mwmp;

PacketSystemSignIn::PacketSystemSignIn(RakNet::RakPeerInterface *peer) : SystemPacket(peer)
{
    packetID = ID_SYSTEM_SIGN_IN;
    orderChannel = CHANNEL_SYSTEM;
}

void PacketSystemSignIn::Packet(RakNet::BitStream *newBitstream, bool send)
{
    SystemPacket::Packet(newBitstream, send);

    BaseSystem::SignIn &signIn = system->signIn;

    // One byte over each bound is read, so that an oversized field is seen and the packet dropped
    if (!RW(signIn.status, send) || signIn.status > BaseSystem::SignIn::Accepted ||
        !RW(signIn.salt, send, false, maxSaltLength + 1) ||
        !RW(signIn.nonce, send, false, maxNonceLength + 1) ||
        !RW(signIn.message, send, false, maxMessageLength + 1) ||
        !RW(signIn.proof, send, false, maxProofLength + 1))
    {
        packetValid = false;
        return;
    }

    if (!send && (signIn.salt.size() > maxSaltLength || signIn.nonce.size() > maxNonceLength
        || signIn.message.size() > maxMessageLength || signIn.proof.size() > maxProofLength))
        packetValid = false;
}
