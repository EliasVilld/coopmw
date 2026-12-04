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

    RW(player->exchangeFullInfo, send);

    if (player->exchangeFullInfo)
    {
        // coop 0.52 (P18) : TES3MP 0.8.1 ecrit ce tableau d'un bloc ; RakNet en inverse alors tous les octets
        // (ordre reseau), donc aussi l'ordre des elements. Lu element par element (cles RefId de 0.52), il
        // faut parcourir les index a rebours pour garder le meme format.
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
