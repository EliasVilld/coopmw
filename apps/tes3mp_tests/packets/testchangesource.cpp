#include "packettestutil.hpp"

#include <components/openmw-mp/Base/BaseStructs.hpp>
#include <components/openmw-mp/Packets/Player/PacketPlayerLevel.hpp>
#include <components/openmw-mp/Packets/Player/PacketPlayerSpellbook.hpp>
#include <components/openmw-mp/Packets/Worldstate/PacketClientScriptGlobal.hpp>

#include <gtest/gtest.h>

namespace
{
    using namespace TES3MPTests;

    TEST(TES3MPChangeSourceTest, playerPacketsKeepTheirSource)
    {
        mwmp::BasePlayer sent;
        sent.changeSource = mwmp::CHANGE_OTHER_MOD;
        sent.spellbookChanges.action = mwmp::SpellbookChanges::ADD;
        mwmp::PacketPlayerSpellbook writer(nullptr);
        writer.setPlayer(&sent);
        const Bytes bytes = writePacket(writer);

        mwmp::BasePlayer received;
        mwmp::PacketPlayerSpellbook reader(nullptr);
        reader.setPlayer(&received);
        readPacket(reader, bytes);
        EXPECT_TRUE(reader.isPacketValid());
        EXPECT_EQ(received.changeSource, mwmp::CHANGE_OTHER_MOD);

        mwmp::BasePlayer level;
        level.changeSource = mwmp::CHANGE_LUA_UNKNOWN;
        level.creatureStats.mLevel = 5;
        mwmp::PacketPlayerLevel levelWriter(nullptr);
        levelWriter.setPlayer(&level);
        mwmp::BasePlayer levelReceived;
        mwmp::PacketPlayerLevel levelReader(nullptr);
        levelReader.setPlayer(&levelReceived);
        readPacket(levelReader, writePacket(levelWriter));
        EXPECT_TRUE(levelReader.isPacketValid());
        EXPECT_EQ(levelReceived.changeSource, mwmp::CHANGE_LUA_UNKNOWN);
        EXPECT_EQ(levelReceived.creatureStats.mLevel, 5);
    }

    TEST(TES3MPChangeSourceTest, unknownSourceIsInvalid)
    {
        mwmp::BasePlayer sent;
        sent.changeSource = 9; // out of range, as a modified client could send
        sent.creatureStats.mLevel = 5;
        mwmp::PacketPlayerLevel writer(nullptr);
        writer.setPlayer(&sent);
        const Bytes bytes = writePacket(writer);

        mwmp::BasePlayer received;
        mwmp::PacketPlayerLevel reader(nullptr);
        reader.setPlayer(&received);
        readPacket(reader, bytes);
        EXPECT_FALSE(reader.isPacketValid());
        EXPECT_EQ(received.changeSource, mwmp::CHANGE_GAME);
    }

    TEST(TES3MPChangeSourceTest, missingSourceIsInvalid)
    {
        mwmp::BaseWorldstate sent;
        sent.changeSource = mwmp::CHANGE_REQUIRED_MOD;
        mwmp::PacketClientScriptGlobal writer(nullptr);
        writer.setWorldstate(&sent);
        const Bytes bytes = writePacket(writer);

        mwmp::BaseWorldstate received;
        mwmp::PacketClientScriptGlobal reader(nullptr);
        reader.setWorldstate(&received);
        readPacket(reader, bytes);
        EXPECT_TRUE(reader.isPacketValid());
        EXPECT_EQ(received.changeSource, mwmp::CHANGE_REQUIRED_MOD);

        // header only: the source byte is missing
        mwmp::BaseWorldstate truncatedReceived;
        mwmp::PacketClientScriptGlobal truncatedReader(nullptr);
        truncatedReader.setWorldstate(&truncatedReceived);
        readPacket(truncatedReader, truncated(bytes, bytes.size() - mwmp::BasePacket::headerSize()));
        EXPECT_FALSE(truncatedReader.isPacketValid());
    }
}
