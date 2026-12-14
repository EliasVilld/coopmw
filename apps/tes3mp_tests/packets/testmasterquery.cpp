#include "packettestutil.hpp"

#include <components/openmw-mp/Master/PacketMasterQuery.hpp>

#include <gtest/gtest.h>

#include <map>
#include <string>

namespace
{
    using namespace TES3MPTests;
    using RakNet::SystemAddress;
    using ServerMap = std::map<SystemAddress, QueryData>;

    const SystemAddress sFirst("192.0.2.1", 25565);
    const SystemAddress sSecond("192.0.2.1", 25566);
    const SystemAddress sThird("192.0.2.1", 25567);

    void setText(QueryData& server, const std::string& key, const std::string& value)
    {
        server.rules[key].type = ServerRule::string;
        server.rules[key].str = value;
    }

    QueryData namedServer(const char* name)
    {
        QueryData server;
        server.SetName(name);
        server.SetVersion("0.8.1");
        return server;
    }

    QueryData describedServer(const char* name)
    {
        QueryData server = namedServer(name);
        server.SetPlayers(1);
        server.players = { "Nerevar" };
        server.plugins = { Plugin("Morrowind.esm", 0x1234u) };
        setText(server, "description", "Password: moon");
        setText(server, "language", "fr");
        return server;
    }

    ServerMap roundTrip(ServerMap servers)
    {
        mwmp::PacketMasterQuery writer(nullptr);
        writer.SetServers(&servers);
        const Bytes bytes = writePacket(writer);

        // Packets of the master server have no GUID after their id
        RakNet::BitStream stream(const_cast<unsigned char*>(bytes.data()), static_cast<unsigned>(bytes.size()), false);
        stream.IgnoreBytes(1);
        ServerMap received;
        mwmp::PacketMasterQuery reader(nullptr);
        reader.SetServers(&received);
        reader.Packet(&stream, false);
        return received;
    }

    TEST(TES3MPMasterQueryTest, serverKeepsItsOwnRules)
    {
        const ServerMap received = roundTrip({ { sFirst, describedServer("A") }, { sSecond, namedServer("B") } });

        ASSERT_EQ(received.size(), 2u);
        const QueryData& server = received.at(sFirst);
        EXPECT_STREQ(server.GetName(), "A");
        EXPECT_STREQ(server.GetVersion(), "0.8.1");
        EXPECT_EQ(server.GetPlayers(), 1);
        EXPECT_EQ(server.rules.at("description").str, "Password: moon");
        EXPECT_EQ(server.rules.at("language").str, "fr");
        EXPECT_EQ(server.players, std::vector<std::string>{ "Nerevar" });
        ASSERT_EQ(server.plugins.size(), 1u);
        EXPECT_EQ(server.plugins[0].name, "Morrowind.esm");
        EXPECT_EQ(server.plugins[0].hash, 0x1234u);
    }

    TEST(TES3MPMasterQueryTest, rulesAreNotCopiedToTheNextServers)
    {
        const ServerMap received = roundTrip(
            { { sFirst, namedServer("A") }, { sSecond, describedServer("B") }, { sThird, namedServer("C") } });

        ASSERT_EQ(received.size(), 3u);
        EXPECT_EQ(received.at(sSecond).rules.count("description"), 1u);
        for (const SystemAddress& address : { sFirst, sThird })
        {
            const QueryData& server = received.at(address);
            EXPECT_EQ(server.rules.count("description"), 0u) << server.GetName();
            EXPECT_EQ(server.rules.count("language"), 0u) << server.GetName();
            EXPECT_TRUE(server.players.empty()) << server.GetName();
            EXPECT_TRUE(server.plugins.empty()) << server.GetName();
        }
    }

    TEST(TES3MPMasterQueryTest, serverWithoutStandardRulesReadsAsEmpty)
    {
        QueryData bare;
        bare.rules.clear();
        const ServerMap received = roundTrip({ { sFirst, describedServer("A") }, { sSecond, bare } });

        ASSERT_EQ(received.size(), 2u);
        const QueryData& server = received.at(sSecond);
        EXPECT_STREQ(server.GetName(), "");
        EXPECT_STREQ(server.GetVersion(), "");
        EXPECT_STREQ(server.GetGameMode(), "");
        EXPECT_EQ(server.GetPlayers(), 0);
        EXPECT_EQ(server.GetMaxPlayers(), 0);
        EXPECT_EQ(server.GetPassword(), 0);
    }
}
