#include "packettestutil.hpp"

#include <components/openmw-mp/Packets/Player/PacketCoopChannel.hpp>

#include <gtest/gtest.h>

#include <string>

namespace
{
    using namespace TES3MPTests;
    using mwmp::PacketCoopChannel;

    Bytes writeMessage(const std::string& channel, const std::string& sender, const std::string& payload)
    {
        mwmp::BasePlayer player;
        player.coopChannel.channel = channel;
        player.coopChannel.sender = sender;
        player.coopChannel.payload = payload;
        PacketCoopChannel packet(nullptr);
        packet.setPlayer(&player);
        return writePacket(packet);
    }

    struct Received
    {
        bool valid;
        mwmp::BasePlayer::CoopChannelMessage message;
    };

    Received readMessage(const Bytes& bytes)
    {
        mwmp::BasePlayer player;
        PacketCoopChannel packet(nullptr);
        packet.setPlayer(&player);
        readPacket(packet, bytes);
        return { packet.isPacketValid(), player.coopChannel };
    }

    TEST(TES3MPCoopChannelTest, validMessageRoundTrip)
    {
        const std::string payload = "{\"key\":\"value\",\"list\":[1,2,3]}";
        const Received received = readMessage(writeMessage("mod.channel", "Player One", payload));
        EXPECT_TRUE(received.valid);
        EXPECT_EQ(received.message.channel, "mod.channel");
        EXPECT_EQ(received.message.sender, "Player One");
        EXPECT_EQ(received.message.payload, payload);
    }

    TEST(TES3MPCoopChannelTest, fieldsAtTheirBoundsAreValid)
    {
        const std::string channel(PacketCoopChannel::MaxChannelSize, 'c');
        const std::string sender(PacketCoopChannel::MaxSenderSize, 's');
        const std::string payload(PacketCoopChannel::MaxPayloadSize, 'p');
        const Received received = readMessage(writeMessage(channel, sender, payload));
        EXPECT_TRUE(received.valid);
        EXPECT_EQ(received.message.channel, channel);
        EXPECT_EQ(received.message.sender, sender);
        EXPECT_EQ(received.message.payload, payload);
    }

    TEST(TES3MPCoopChannelTest, emptyPayloadIsValid)
    {
        EXPECT_TRUE(readMessage(writeMessage("mod.channel", "", "")).valid);
    }

    TEST(TES3MPCoopChannelTest, emptyChannelIsInvalid)
    {
        EXPECT_FALSE(readMessage(writeMessage("", "Player One", "data")).valid);
    }

    TEST(TES3MPCoopChannelTest, channelOverItsBoundIsInvalid)
    {
        const std::string channel(PacketCoopChannel::MaxChannelSize + 1, 'c');
        EXPECT_FALSE(readMessage(writeMessage(channel, "Player One", "data")).valid);
    }

    TEST(TES3MPCoopChannelTest, senderOverItsBoundIsInvalid)
    {
        const std::string sender(PacketCoopChannel::MaxSenderSize + 1, 's');
        EXPECT_FALSE(readMessage(writeMessage("mod.channel", sender, "data")).valid);
    }

    TEST(TES3MPCoopChannelTest, payloadOverItsBoundIsInvalid)
    {
        const std::string payload(PacketCoopChannel::MaxPayloadSize + 1, 'p');
        EXPECT_FALSE(readMessage(writeMessage("mod.channel", "Player One", payload)).valid);
    }

    // The writer already cuts a field one byte over its bound: a modified client is written by hand
    TEST(TES3MPCoopChannelTest, handWrittenOversizedPayloadIsReadBoundedAndInvalid)
    {
        const std::string payload(PacketCoopChannel::MaxPayloadSize * 3, 'p');
        RakNet::BitStream stream;
        stream.Write(static_cast<unsigned char>(0));
        stream.Write(RakNet::RakNetGUID());
        RawWriter writer(stream);
        writer.writeString("mod.channel", 1024);
        writer.writeString("Player One", 1024);
        writer.writeString(payload, payload.size());
        const Bytes bytes = toBytes(stream);
        ASSERT_GT(bytes.size(), payload.size());

        const Received received = readMessage(bytes);
        EXPECT_FALSE(received.valid);
        EXPECT_EQ(received.message.channel, "mod.channel");
        EXPECT_EQ(received.message.payload.size(), PacketCoopChannel::MaxPayloadSize + 1);
    }

    TEST(TES3MPCoopChannelTest, truncatedMessageIsInvalid)
    {
        const Bytes bytes = writeMessage("mod.channel", "Player One", "some payload");
        for (std::size_t removed = 1; removed < bytes.size() - mwmp::BasePacket::headerSize(); ++removed)
            EXPECT_FALSE(readMessage(truncated(bytes, removed)).valid) << "removed " << removed << " bytes";
    }
}
