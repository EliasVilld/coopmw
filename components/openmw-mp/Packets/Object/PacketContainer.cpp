#include <components/openmw-mp/NetworkMessages.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include "PacketContainer.hpp"

using namespace mwmp;

PacketContainer::PacketContainer(RakNet::RakPeerInterface *peer) : ObjectPacket(peer)
{
    packetID = ID_CONTAINER;
    hasCellData = true;
}

void PacketContainer::Packet(RakNet::BitStream *newBitstream, bool send)
{
    if (!PacketHeader(newBitstream, send))
        return;

    RW(objectList->action, send);
    RW(objectList->containerSubAction, send);

    for (unsigned int i = 0; i < objectList->baseObjectCount; i++)
    {
        BaseObject baseObject;
        if (send)
        {
            baseObject = objectList->baseObjects.at(i);
            baseObject.containerItemCount = (unsigned int) (baseObject.containerItems.size());
        }
        else
            baseObject.containerItems.clear();

        Object(baseObject, send);

        RW(baseObject.containerItemCount, send);

        if (baseObject.containerItemCount > maxObjects || baseObject.refId.empty() || (baseObject.refNum != 0 && baseObject.mpNum != 0))
        {
            objectList->isValid = false;
            // coop: diagnostic for packets from the 0.8.1 server rejected by this client
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "ID_CONTAINER rejected: action %i, subAction %i, object %u/%u, refId '%s', refNum %u, mpNum %u, itemCount %u (max %u)",
                (int) objectList->action, (int) objectList->containerSubAction, i + 1, objectList->baseObjectCount,
                baseObject.refId.c_str(), baseObject.refNum, baseObject.mpNum, baseObject.containerItemCount, (unsigned int) maxObjects);
            return;
        }

        if (!send)
            boundCount(baseObject.containerItemCount);

        ContainerItem containerItem;

        for (unsigned int j = 0; j < baseObject.containerItemCount; j++)
        {
            if (send)
                containerItem = baseObject.containerItems.at(j);

            RW(containerItem.refId, send, true);
            RW(containerItem.count, send);
            RW(containerItem.charge, send);
            RW(containerItem.enchantmentCharge, send);
            RW(containerItem.soul, send, true);
            RW(containerItem.actionCount, send);

            if (!send)
                baseObject.containerItems.push_back(containerItem);
        }
        if (!send)
            objectList->baseObjects.push_back(baseObject);
    }
}
