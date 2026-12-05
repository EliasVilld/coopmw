#include "PacketPlayerAttribute.hpp"

#include <components/esm/attr.hpp>
#include <components/openmw-mp/NetworkMessages.hpp>

using namespace mwmp;

PacketPlayerAttribute::PacketPlayerAttribute(RakNet::RakPeerInterface *peer) : PlayerPacket(peer)
{
    packetID = ID_PLAYER_ATTRIBUTE;
}

void PacketPlayerAttribute::Packet(RakNet::BitStream *newBitstream, bool send)
{
    PlayerPacket::Packet(newBitstream, send);

    RWChangeSource(player->changeSource, send);

    RW(player->exchangeFullInfo, send);

    if (player->exchangeFullInfo)
    {
        // tes3mp change (coop 0.52): TES3MP 0.8.1 writes this array in one block; RakNet then reverses all its bytes
        // (network order), so the order of the elements too. Read element by element (RefId keys in 0.52), the
        // indexes must be walked backwards to keep the same format.
        for (int attributeIndex = ESM::Attribute::Length - 1; attributeIndex >= 0; --attributeIndex)
            RW(player->creatureStats.mAttributes[ESM::Attribute::indexToRefId(attributeIndex)], send);
        for (int attributeIndex = ESM::Attribute::Length - 1; attributeIndex >= 0; --attributeIndex)
            RW(player->npcStats.mSkillIncrease[ESM::Attribute::indexToRefId(attributeIndex)], send);
    }
    else
    {
        uint32_t count;

        if (send)
            count = static_cast<uint32_t>(player->attributeIndexChanges.size());

        RW(count, send);

        if (!send)
        {
            player->attributeIndexChanges.clear();
            player->attributeIndexChanges.resize(boundCount(count));
        }

        for (auto &&attributeIndex : player->attributeIndexChanges)
        {
            RW(attributeIndex, send);

            if (attributeIndex >= 8)
            {
                packetValid = false;
                return;
            }

            const ESM::RefId attributeId = ESM::Attribute::indexToRefId(attributeIndex);
            RW(player->creatureStats.mAttributes[attributeId], send);
            RW(player->npcStats.mSkillIncrease[attributeId], send);
        }
    }
}
