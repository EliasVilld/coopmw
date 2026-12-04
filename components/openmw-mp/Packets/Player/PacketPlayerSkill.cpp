#include "PacketPlayerSkill.hpp"

#include <components/openmw-mp/NetworkMessages.hpp>
#include <components/esm3/creaturestats.hpp>
#include <components/esm3/loadskil.hpp>

using namespace mwmp;

PacketPlayerSkill::PacketPlayerSkill(RakNet::RakPeerInterface *peer) : PlayerPacket(peer)
{
    packetID = ID_PLAYER_SKILL;
}

void PacketPlayerSkill::Packet(RakNet::BitStream *newBitstream, bool send)
{
    PlayerPacket::Packet(newBitstream, send);

    RW(player->exchangeFullInfo, send);

    if (player->exchangeFullInfo)
    {
        // coop 0.52 (P18) : TES3MP 0.8.1 ecrit ce tableau d'un bloc ; RakNet en inverse alors tous les octets
        // (ordre reseau), donc aussi l'ordre des elements. Lu element par element (cles RefId de 0.52), il
        // faut parcourir les index a rebours pour garder le meme format.
        for (int skillIndex = ESM::Skill::Length - 1; skillIndex >= 0; --skillIndex)
            RW(player->npcStats.mSkills[ESM::Skill::indexToRefId(skillIndex)], send);
    }
    else
    {
        uint32_t count;

        if (send)
            count = static_cast<uint32_t>(player->skillIndexChanges.size());

        RW(count, send);

        if (!send)
        {
            player->skillIndexChanges.clear();
            player->skillIndexChanges.resize(boundCount(count));
        }

        for (auto &&skillId : player->skillIndexChanges)
        {
            RW(skillId, send);
            if (skillId >= 27)
            {
                packetValid = false;
                return;
            }
            RW(player->npcStats.mSkills[ESM::Skill::indexToRefId(skillId)], send);
        }
    }
}
