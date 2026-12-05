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

    RWChangeSource(player->changeSource, send);

    RW(player->exchangeFullInfo, send);

    if (player->exchangeFullInfo)
    {
        // tes3mp change (coop 0.52): TES3MP 0.8.1 writes this array in one block; RakNet then reverses all its bytes
        // (network order), so the order of the elements too. Read element by element (RefId keys in 0.52), the
        // indexes must be walked backwards to keep the same format.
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
