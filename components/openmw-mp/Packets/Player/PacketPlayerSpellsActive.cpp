#include "PacketPlayerSpellsActive.hpp"
#include <components/openmw-mp/Packets/ActiveEffectWire.hpp>
#include <components/openmw-mp/NetworkMessages.hpp>

using namespace mwmp;

PacketPlayerSpellsActive::PacketPlayerSpellsActive(RakNet::RakPeerInterface *peer) : PlayerPacket(peer)
{
    packetID = ID_PLAYER_SPELLS_ACTIVE;
}

void PacketPlayerSpellsActive::Packet(RakNet::BitStream *newBitstream, bool send)
{
    PlayerPacket::Packet(newBitstream, send);

    RW(player->spellsActiveChanges.action, send);

    uint32_t count;

    if (send)
        count = static_cast<uint32_t>(player->spellsActiveChanges.activeSpells.size());

    RW(count, send);

    if (!send)
    {
        player->spellsActiveChanges.activeSpells.clear();
        player->spellsActiveChanges.activeSpells.resize(boundCount(count));
    }

    for (auto&& activeSpell : player->spellsActiveChanges.activeSpells)
    {
        RW(activeSpell.id, send, true);
        RW(activeSpell.isStackingSpell, send);
        RW(activeSpell.timestampDay, send);
        RW(activeSpell.timestampHour, send);
        RW(activeSpell.params.mDisplayName, send, true);

        RW(activeSpell.isEquipmentSpell, send);
        if (activeSpell.isEquipmentSpell)
            RW(activeSpell.equipmentSlot, send);
        else
            activeSpell.equipmentSlot = -1;

        RW(activeSpell.caster.isPlayer, send);

        if (activeSpell.caster.isPlayer)
        {
            RW(activeSpell.caster.guid, send);
        }
        else
        {
            RW(activeSpell.caster.refId, send, true);
            RW(activeSpell.caster.refNum, send);
            RW(activeSpell.caster.mpNum, send);
        }

        uint32_t effectCount;

        if (send)
            effectCount = static_cast<uint32_t>(activeSpell.params.mEffects.size());

        RW(effectCount, send);

        if (effectCount > maxEffects)
        {
            return;
        }

        if (!send)
        {
            activeSpell.params.mEffects.clear();
            activeSpell.params.mEffects.resize(boundCount(effectCount));
        }

        for (auto&& effect : activeSpell.params.mEffects)
        {
            // tes3mp change (coop 0.52): 0.8.1 network format (see ActiveEffectWire.hpp)
            ActiveEffectWire wire;
            if (send)
                wire = toWire(effect);
            RW(wire.effectId, send);
            RW(wire.arg, send);
            RW(wire.magnitude, send);
            RW(wire.duration, send);
            RW(wire.timeLeft, send);
            if (!send)
                fromWire(wire, effect);
        }
    }
}
