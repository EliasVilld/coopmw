#include "packettestutil.hpp"

#include <components/openmw-mp/Base/BaseWorldstate.hpp>
#include <components/openmw-mp/Packets/Worldstate/PacketRecordDynamic.hpp>

#include <gtest/gtest.h>

#include <cstdint>

namespace
{
    using namespace TES3MPTests;

    Bytes writeSpells(std::size_t spellCount, std::size_t effectCount)
    {
        mwmp::BaseWorldstate worldstate;
        worldstate.recordsType = mwmp::RECORD_TYPE::SPELL;
        for (std::size_t i = 0; i < spellCount; ++i)
        {
            mwmp::SpellRecord record;
            record.data.mName = "Test";
            record.data.mData.mType = record.data.mData.mCost = record.data.mData.mFlags = 0;
            record.data.mEffects.mList.resize(effectCount);
            worldstate.spellRecords.push_back(record);
        }
        mwmp::PacketRecordDynamic packet(nullptr);
        packet.setWorldstate(&worldstate);
        return writePacket(packet);
    }

    // What a server keeps of a packet that announces this many records and stops there
    bool readAnnounced(uint32_t count, mwmp::BaseWorldstate& worldstate)
    {
        RakNet::BitStream stream;
        for (unsigned int i = 0; i < mwmp::BasePacket::headerSize(); ++i)
            stream.Write(static_cast<uint8_t>(0));
        stream.Write(static_cast<unsigned short>(mwmp::RECORD_TYPE::SPELL));
        stream.Write(static_cast<unsigned int>(count));
        mwmp::PacketRecordDynamic packet(nullptr);
        packet.setWorldstate(&worldstate);
        readPacket(packet, toBytes(stream));
        return packet.isPacketValid();
    }

    TEST(TES3MPRecordPacketTest, readsTheRecordsSent)
    {
        mwmp::BaseWorldstate worldstate;
        mwmp::PacketRecordDynamic packet(nullptr);
        packet.setWorldstate(&worldstate);
        readPacket(packet, writeSpells(2, 3));
        EXPECT_TRUE(packet.isPacketValid());
        EXPECT_EQ(worldstate.recordsCount, 2u);
        ASSERT_EQ(worldstate.spellRecords.size(), 2u);
        EXPECT_EQ(worldstate.spellRecords[1].data.mEffects.mList.size(), 3u);
    }

    TEST(TES3MPRecordPacketTest, tooManyRecordsMakePacketInvalid)
    {
        mwmp::BaseWorldstate worldstate;
        EXPECT_FALSE(readAnnounced(3001, worldstate));
        // the scripts read that many records
        EXPECT_EQ(worldstate.recordsCount, 0u);
    }

    TEST(TES3MPRecordPacketTest, recordsThatAreNotInThePacketAreNotAllocated)
    {
        mwmp::BaseWorldstate worldstate;
        EXPECT_FALSE(readAnnounced(3000, worldstate));
        EXPECT_EQ(worldstate.recordsCount, 0u);
        EXPECT_TRUE(worldstate.spellRecords.empty());
    }

    TEST(TES3MPRecordPacketTest, tooManyEffectsMakePacketInvalid)
    {
        mwmp::BaseWorldstate worldstate;
        mwmp::PacketRecordDynamic packet(nullptr);
        packet.setWorldstate(&worldstate);
        readPacket(packet, writeSpells(1, 101));
        EXPECT_FALSE(packet.isPacketValid());
    }
}
