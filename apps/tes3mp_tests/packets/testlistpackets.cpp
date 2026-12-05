#include "packettestutil.hpp"

#include <components/openmw-mp/Base/BaseObject.hpp>
#include <components/openmw-mp/Packets/Object/PacketObjectDelete.hpp>

#include <gtest/gtest.h>

#include <cstdint>

namespace
{
    using namespace TES3MPTests;

    mwmp::BaseObject makeObject(const char* refId, unsigned int refNumIndex, unsigned int mpNum)
    {
        mwmp::BaseObject object;
        object.refId = refId;
        object.refNum = refNumIndex;
        object.mpNum = mpNum;
        return object;
    }

    Bytes writeObjectList()
    {
        mwmp::BaseObjectList list;
        list.packetOrigin = 0;
        list.cell.mName = "Test Cell";
        list.baseObjects.push_back(makeObject("misc_com_bottle_01", 10, 0));
        list.baseObjects.push_back(makeObject("misc_com_bucket_01", 11, 25));
        mwmp::PacketObjectDelete packet(nullptr);
        packet.setObjectList(&list);
        return writePacket(packet);
    }

    struct Received
    {
        bool packetValid;
        bool listValid;
        mwmp::BaseObjectList list;
    };

    Received readObjectList(const Bytes& bytes)
    {
        Received received;
        received.list.isValid = true;
        mwmp::PacketObjectDelete packet(nullptr);
        packet.setObjectList(&received.list);
        readPacket(packet, bytes);
        received.packetValid = packet.isPacketValid();
        received.listValid = received.list.isValid;
        return received;
    }

    TEST(TES3MPObjectListTest, roundTrip)
    {
        const Received received = readObjectList(writeObjectList());
        EXPECT_TRUE(received.packetValid);
        EXPECT_TRUE(received.listValid);
        EXPECT_EQ(received.list.cell.mName, "Test Cell");
        ASSERT_EQ(received.list.baseObjects.size(), 2u);
        EXPECT_EQ(received.list.baseObjects[0].refId, "misc_com_bottle_01");
        EXPECT_EQ(received.list.baseObjects[0].refNum, 10u);
        EXPECT_EQ(received.list.baseObjects[1].refId, "misc_com_bucket_01");
        EXPECT_EQ(received.list.baseObjects[1].refNum, 11u);
        EXPECT_EQ(received.list.baseObjects[1].mpNum, 25u);
    }

    TEST(TES3MPObjectListTest, truncatedListIsInvalid)
    {
        const Bytes bytes = writeObjectList();
        EXPECT_FALSE(readObjectList(truncated(bytes, 1)).packetValid);
        EXPECT_FALSE(readObjectList(truncated(bytes, 6)).packetValid);
        EXPECT_FALSE(readObjectList(truncated(bytes, bytes.size() / 2)).packetValid);
    }

    // Header of an object list with the given count and nothing after it
    Bytes objectListHeader(unsigned int count)
    {
        RakNet::BitStream stream;
        stream.Write(static_cast<unsigned char>(0));
        stream.Write(RakNet::RakNetGUID());
        stream.Write(static_cast<unsigned char>(0)); // packet origin: gameplay
        stream.Write(count);
        return toBytes(stream);
    }

    // Object lists are bounded by a fixed count (maxObjects in ObjectPacket.hpp)
    constexpr unsigned int maxObjects = 3000;

    TEST(TES3MPObjectListTest, objectCountAtTheLimitIsKept)
    {
        const Received received = readObjectList(objectListHeader(maxObjects));
        EXPECT_TRUE(received.listValid);
        EXPECT_EQ(received.list.baseObjectCount, maxObjects);
        // No object data follows: the reads fail and the packet itself is dropped
        EXPECT_FALSE(received.packetValid);
    }

    TEST(TES3MPObjectListTest, objectCountOneOverTheLimitIsRefused)
    {
        const Received received = readObjectList(objectListHeader(maxObjects + 1));
        EXPECT_FALSE(received.listValid);
        EXPECT_TRUE(received.list.baseObjects.empty());
    }

    TEST(TES3MPObjectListTest, hugeObjectCountIsRefused)
    {
        const Received received = readObjectList(objectListHeader(0xFFFFFFFF));
        EXPECT_FALSE(received.listValid);
        EXPECT_TRUE(received.list.baseObjects.empty());
    }
}
