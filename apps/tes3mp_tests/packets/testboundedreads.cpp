#include "packettestutil.hpp"

#include <components/openmw-mp/Packets/BasePacket.hpp>
#include <components/openmw-mp/Packets/Player/PacketPlayerBook.hpp>

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <string>

namespace
{
    using namespace TES3MPTests;

    // Exposes the bounded readers of BasePacket on a raw stream
    class BoundedReader : public mwmp::BasePacket
    {
    public:
        explicit BoundedReader(RakNet::BitStream& stream)
            : mwmp::BasePacket(nullptr)
        {
            BasePacket::Packet(&stream, false);
        }

        template <class T>
        bool read(T& value)
        {
            return RW(value, false);
        }

        bool readString(std::string& value, std::string::size_type maxSize)
        {
            return RW(value, false, false, maxSize);
        }

        template <class T>
        T bound(T& count)
        {
            return boundCount(count);
        }

        bool readResult(bool result) { return checkRead(result); }
    };

    TEST(TES3MPBoundedReadsTest, readPastEndMakesPacketInvalid)
    {
        RakNet::BitStream stream;
        stream.Write(static_cast<uint16_t>(7));

        BoundedReader reader(stream);
        uint32_t value = 0;
        EXPECT_FALSE(reader.read(value));
        EXPECT_FALSE(reader.isPacketValid());
    }

    TEST(TES3MPBoundedReadsTest, positionThatIsNotANumberMakesPacketInvalid)
    {
        ESM::Position position{};
        position.rot[2] = std::numeric_limits<float>::quiet_NaN();
        RakNet::BitStream stream;
        stream.Write(position);

        BoundedReader reader(stream);
        ESM::Position value{};
        EXPECT_FALSE(reader.read(value));
        EXPECT_FALSE(reader.isPacketValid());
    }

    TEST(TES3MPBoundedReadsTest, completeReadKeepsPacketValid)
    {
        RakNet::BitStream stream;
        stream.Write(static_cast<uint32_t>(42));

        BoundedReader reader(stream);
        uint32_t value = 0;
        EXPECT_TRUE(reader.read(value));
        EXPECT_EQ(value, 42u);
        EXPECT_TRUE(reader.isPacketValid());
    }

    TEST(TES3MPBoundedReadsTest, failedReadResultMakesPacketInvalid)
    {
        RakNet::BitStream stream;
        BoundedReader reader(stream);
        EXPECT_TRUE(reader.readResult(true));
        EXPECT_TRUE(reader.isPacketValid());
        EXPECT_FALSE(reader.readResult(false));
        EXPECT_FALSE(reader.isPacketValid());
    }

    TEST(TES3MPBoundedReadsTest, countAboveRemainingBytesIsReadAsZero)
    {
        RakNet::BitStream stream;
        stream.Write(static_cast<uint32_t>(0xFFFFFFFF));
        stream.Write(static_cast<uint16_t>(1));

        BoundedReader reader(stream);
        uint32_t count = 0;
        ASSERT_TRUE(reader.read(count));
        EXPECT_EQ(reader.bound(count), 0u);
        EXPECT_EQ(count, 0u);
        EXPECT_FALSE(reader.isPacketValid());
    }

    TEST(TES3MPBoundedReadsTest, countEqualToRemainingBytesIsKept)
    {
        RakNet::BitStream stream;
        stream.Write(static_cast<uint32_t>(3));
        stream.Write(static_cast<uint8_t>(1));
        stream.Write(static_cast<uint8_t>(2));
        stream.Write(static_cast<uint8_t>(3));

        BoundedReader reader(stream);
        uint32_t count = 0;
        ASSERT_TRUE(reader.read(count));
        EXPECT_EQ(reader.bound(count), 3u);
        EXPECT_TRUE(reader.isPacketValid());
    }

    TEST(TES3MPBoundedReadsTest, countOneAboveRemainingBytesIsRefused)
    {
        RakNet::BitStream stream;
        stream.Write(static_cast<uint32_t>(4));
        stream.Write(static_cast<uint8_t>(1));
        stream.Write(static_cast<uint8_t>(2));
        stream.Write(static_cast<uint8_t>(3));

        BoundedReader reader(stream);
        uint32_t count = 0;
        ASSERT_TRUE(reader.read(count));
        EXPECT_EQ(reader.bound(count), 0u);
        EXPECT_FALSE(reader.isPacketValid());
    }

    TEST(TES3MPBoundedReadsTest, negativeCountIsRefused)
    {
        RakNet::BitStream stream;
        stream.Write(static_cast<int32_t>(-1));
        stream.Write(static_cast<uint32_t>(0));

        BoundedReader reader(stream);
        int32_t count = 0;
        ASSERT_TRUE(reader.read(count));
        EXPECT_EQ(reader.bound(count), 0);
        EXPECT_FALSE(reader.isPacketValid());
    }

    TEST(TES3MPBoundedReadsTest, stringIsCutAtItsBoundOnRead)
    {
        RakNet::BitStream stream;
        RawWriter(stream).writeString("abcdefgh", 64);

        BoundedReader reader(stream);
        std::string value;
        EXPECT_TRUE(reader.readString(value, 4));
        EXPECT_EQ(value, "abcd");
        EXPECT_TRUE(reader.isPacketValid());
    }

    TEST(TES3MPBoundedReadsTest, stringIsCutAtItsBoundOnWrite)
    {
        RakNet::BitStream stream;
        RawWriter(stream).writeString("abcdefgh", 3);

        BoundedReader reader(stream);
        std::string value;
        EXPECT_TRUE(reader.readString(value, 64));
        EXPECT_EQ(value, "abc");
    }

    TEST(TES3MPBoundedReadsTest, truncatedStringMakesPacketInvalid)
    {
        RakNet::BitStream full;
        RawWriter(full).writeString("abcdefgh", 64);
        const Bytes bytes = truncated(
            Bytes(full.GetData(), full.GetData() + full.GetNumberOfBytesUsed()), 3);

        Bytes copy = bytes;
        RakNet::BitStream stream(copy.data(), static_cast<unsigned int>(copy.size()), false);
        BoundedReader reader(stream);
        std::string value = "previous";
        EXPECT_FALSE(reader.readString(value, 64));
        EXPECT_TRUE(value.empty());
        EXPECT_FALSE(reader.isPacketValid());
    }

    TEST(TES3MPBoundedReadsTest, hugeListCountAllocatesNothing)
    {
        mwmp::BasePlayer player;
        mwmp::PacketPlayerBook packet(nullptr);
        packet.setPlayer(&player);

        RakNet::BitStream stream;
        stream.Write(static_cast<unsigned char>(0));
        stream.Write(RakNet::RakNetGUID());
        stream.Write(static_cast<uint32_t>(0x7FFFFFFF));
        const Bytes bytes(stream.GetData(), stream.GetData() + stream.GetNumberOfBytesUsed());

        readPacket(packet, bytes);
        EXPECT_FALSE(packet.isPacketValid());
        EXPECT_TRUE(player.bookChanges.empty());
        EXPECT_EQ(player.bookChanges.capacity(), 0u);
    }

    TEST(TES3MPBoundedReadsTest, listPacketRoundTrip)
    {
        mwmp::BasePlayer sent;
        sent.bookChanges.push_back({ "bk_firstbook" });
        sent.bookChanges.push_back({ "bk_secondbook" });
        mwmp::PacketPlayerBook writer(nullptr);
        writer.setPlayer(&sent);
        const Bytes bytes = writePacket(writer);

        mwmp::BasePlayer received;
        mwmp::PacketPlayerBook reader(nullptr);
        reader.setPlayer(&received);
        readPacket(reader, bytes);

        EXPECT_TRUE(reader.isPacketValid());
        ASSERT_EQ(received.bookChanges.size(), 2u);
        EXPECT_EQ(received.bookChanges[0].bookId, "bk_firstbook");
        EXPECT_EQ(received.bookChanges[1].bookId, "bk_secondbook");
    }

    TEST(TES3MPBoundedReadsTest, truncatedListPacketIsInvalid)
    {
        mwmp::BasePlayer sent;
        sent.bookChanges.push_back({ "bk_firstbook" });
        sent.bookChanges.push_back({ "bk_secondbook" });
        mwmp::PacketPlayerBook writer(nullptr);
        writer.setPlayer(&sent);
        const Bytes bytes = writePacket(writer);

        mwmp::BasePlayer received;
        mwmp::PacketPlayerBook reader(nullptr);
        reader.setPlayer(&received);
        readPacket(reader, truncated(bytes, 4));

        EXPECT_FALSE(reader.isPacketValid());
    }
}
