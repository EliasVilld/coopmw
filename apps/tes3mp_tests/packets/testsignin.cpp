#include "packettestutil.hpp"

#include <components/openmw-mp/Packets/System/PacketSystemHandshake.hpp>
#include <components/openmw-mp/Packets/System/PacketSystemSignIn.hpp>

#include <gtest/gtest.h>

#include <string>

namespace
{
    using namespace TES3MPTests;
    using mwmp::BaseSystem;
    using mwmp::PacketSystemHandshake;
    using mwmp::PacketSystemSignIn;

    template <class PacketType>
    Bytes writeSystem(BaseSystem& system)
    {
        PacketType packet(nullptr);
        packet.setSystem(&system);
        return writePacket(packet);
    }

    template <class PacketType>
    bool readSystem(const Bytes& bytes, BaseSystem& system)
    {
        PacketType packet(nullptr);
        packet.setSystem(&system);
        readPacket(packet, bytes);
        return packet.isPacketValid();
    }

    BaseSystem handshake(const std::string& name, uint8_t intent)
    {
        BaseSystem system;
        system.playerName = name;
        system.serverPassword = "server";
        system.connectIntent = intent;
        return system;
    }

    BaseSystem challenge()
    {
        BaseSystem system;
        system.signIn.status = BaseSystem::SignIn::Challenge;
        system.signIn.salt = std::string(64, 's');
        system.signIn.nonce = std::string(32, 'n');
        system.signIn.message = "Wrong password.";
        return system;
    }

    TEST(TES3MPSignInTest, handshakeKeepsNameAndIntent)
    {
        BaseSystem sent = handshake("Player One", BaseSystem::IntentResume);
        BaseSystem received;
        EXPECT_TRUE(readSystem<PacketSystemHandshake>(writeSystem<PacketSystemHandshake>(sent), received));
        EXPECT_EQ(received.playerName, "Player One");
        EXPECT_EQ(received.serverPassword, "server");
        EXPECT_EQ(received.connectIntent, BaseSystem::IntentResume);
    }

    TEST(TES3MPSignInTest, handshakeWithUnknownIntentIsInvalid)
    {
        BaseSystem sent = handshake("Player One", 3);
        BaseSystem received;
        EXPECT_FALSE(readSystem<PacketSystemHandshake>(writeSystem<PacketSystemHandshake>(sent), received));
    }

    TEST(TES3MPSignInTest, truncatedHandshakeIsInvalid)
    {
        BaseSystem sent = handshake("Player One", BaseSystem::IntentCreate);
        const Bytes bytes = writeSystem<PacketSystemHandshake>(sent);
        for (std::size_t removed = 1; removed < bytes.size() - mwmp::BasePacket::headerSize(); ++removed)
        {
            BaseSystem received;
            EXPECT_FALSE(readSystem<PacketSystemHandshake>(truncated(bytes, removed), received))
                << "removed " << removed << " bytes";
        }
    }

    TEST(TES3MPSignInTest, challengeRoundTrip)
    {
        BaseSystem sent = challenge();
        BaseSystem received;
        EXPECT_TRUE(readSystem<PacketSystemSignIn>(writeSystem<PacketSystemSignIn>(sent), received));
        EXPECT_EQ(received.signIn.status, BaseSystem::SignIn::Challenge);
        EXPECT_EQ(received.signIn.salt, sent.signIn.salt);
        EXPECT_EQ(received.signIn.nonce, sent.signIn.nonce);
        EXPECT_EQ(received.signIn.message, "Wrong password.");
        EXPECT_TRUE(received.signIn.proof.empty());
    }

    TEST(TES3MPSignInTest, fieldsAtTheirBoundsAreValid)
    {
        BaseSystem sent;
        sent.signIn.status = BaseSystem::SignIn::Proof;
        sent.signIn.salt = std::string(PacketSystemSignIn::maxSaltLength, 's');
        sent.signIn.nonce = std::string(PacketSystemSignIn::maxNonceLength, 'n');
        sent.signIn.message = std::string(PacketSystemSignIn::maxMessageLength, 'm');
        sent.signIn.proof = std::string(PacketSystemSignIn::maxProofLength, 'p');
        BaseSystem received;
        EXPECT_TRUE(readSystem<PacketSystemSignIn>(writeSystem<PacketSystemSignIn>(sent), received));
        EXPECT_EQ(received.signIn.proof, sent.signIn.proof);
    }

    TEST(TES3MPSignInTest, unknownStatusIsInvalid)
    {
        BaseSystem sent = challenge();
        sent.signIn.status = 3;
        BaseSystem received;
        EXPECT_FALSE(readSystem<PacketSystemSignIn>(writeSystem<PacketSystemSignIn>(sent), received));
    }

    TEST(TES3MPSignInTest, proofOverItsBoundIsInvalid)
    {
        BaseSystem sent;
        sent.signIn.status = BaseSystem::SignIn::Proof;
        sent.signIn.proof = std::string(PacketSystemSignIn::maxProofLength + 1, 'p');
        BaseSystem received;
        EXPECT_FALSE(readSystem<PacketSystemSignIn>(writeSystem<PacketSystemSignIn>(sent), received));
    }

    // A modified client writes a huge proof by hand: read up to its bound, then the packet is refused
    TEST(TES3MPSignInTest, handWrittenOversizedProofIsInvalid)
    {
        const std::string proof(PacketSystemSignIn::maxProofLength * 50, 'p');
        RakNet::BitStream stream;
        stream.Write(static_cast<unsigned char>(0));
        stream.Write(RakNet::RakNetGUID());
        stream.Write(static_cast<uint8_t>(BaseSystem::SignIn::Proof));
        RawWriter writer(stream);
        writer.writeString("", 1024);
        writer.writeString("", 1024);
        writer.writeString("", 1024);
        writer.writeString(proof, proof.size());
        BaseSystem received;
        EXPECT_FALSE(readSystem<PacketSystemSignIn>(toBytes(stream), received));
        EXPECT_LE(received.signIn.proof.size(), PacketSystemSignIn::maxProofLength + 1);
    }

    TEST(TES3MPSignInTest, truncatedSignInIsInvalid)
    {
        BaseSystem sent = challenge();
        const Bytes bytes = writeSystem<PacketSystemSignIn>(sent);
        for (std::size_t removed = 1; removed < bytes.size() - mwmp::BasePacket::headerSize(); ++removed)
        {
            BaseSystem received;
            EXPECT_FALSE(readSystem<PacketSystemSignIn>(truncated(bytes, removed), received))
                << "removed " << removed << " bytes";
        }
    }
}
