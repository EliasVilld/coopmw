#include "packettestutil.hpp"

#include <components/openmw-mp/Packets/PacketPreInit.hpp>
#include <components/openmw-mp/RequiredMods.hpp>

#include <gtest/gtest.h>

#include <string>

namespace
{
    using namespace TES3MPTests;
    using mwmp::LoadedFile;
    using mwmp::PacketPreInit;
    using mwmp::RequiredMod;
    using mwmp::RequiredModList;
    using mwmp::RequiredModProblem;

    struct PreInitData
    {
        PacketPreInit::PluginContainer checksums;
        std::vector<LoadedFile> luaFiles;
        RequiredModList requiredMods;
    };

    Bytes writePreInit(PreInitData& data)
    {
        PacketPreInit packet(nullptr);
        packet.setChecksums(&data.checksums);
        packet.setLuaFiles(&data.luaFiles);
        packet.setRequiredMods(&data.requiredMods);
        return writePacket(packet);
    }

    bool readPreInit(const Bytes& bytes, PreInitData& data)
    {
        PacketPreInit packet(nullptr);
        packet.setChecksums(&data.checksums);
        packet.setLuaFiles(&data.luaFiles);
        packet.setRequiredMods(&data.requiredMods);
        readPacket(packet, bytes);
        return packet.isPacketValid();
    }

    RequiredModList tamrielData()
    {
        return { { "Tamriel Data", "https://example.invalid/td",
            { { "Tamriel_Data.esm", {} }, { "Tamriel_Data.omwscripts", { 0x1234u, 0x5678u } } } } };
    }

    TEST(TES3MPRequiredModsTest, clientListsKeepTheirLuaFiles)
    {
        PreInitData sent;
        sent.checksums = { { "Morrowind.esm", { 0xABCDu } } };
        sent.luaFiles = { { "Extra.omwscripts", 0x42u }, { "Other.omwscripts", 7u } };
        PreInitData received;
        ASSERT_TRUE(readPreInit(writePreInit(sent), received));
        EXPECT_EQ(received.checksums, sent.checksums);
        EXPECT_EQ(received.luaFiles, sent.luaFiles);
        EXPECT_TRUE(received.requiredMods.empty());
    }

    TEST(TES3MPRequiredModsTest, acceptedAnswerCarriesTheRequiredMods)
    {
        PreInitData sent; // no checksums: the server accepts the client
        sent.requiredMods = tamrielData();
        PreInitData received;
        ASSERT_TRUE(readPreInit(writePreInit(sent), received));
        EXPECT_TRUE(received.checksums.empty());
        ASSERT_EQ(received.requiredMods.size(), 1u);
        EXPECT_EQ(received.requiredMods[0].name, "Tamriel Data");
        EXPECT_EQ(received.requiredMods[0].link, "https://example.invalid/td");
        ASSERT_EQ(received.requiredMods[0].files.size(), 2u);
        EXPECT_EQ(received.requiredMods[0].files[1].hashes, (std::vector<uint32_t>{ 0x1234u, 0x5678u }));
        EXPECT_TRUE(received.requiredMods[0].version.empty());

        sent.requiredMods[0].version = "21.10";
        PreInitData again;
        ASSERT_TRUE(readPreInit(writePreInit(sent), again));
        EXPECT_EQ(again.requiredMods[0].version, "21.10");
    }

    TEST(TES3MPRequiredModsTest, shownVersionIsDeclaredElseTheFirstHash)
    {
        RequiredModList required = tamrielData();
        EXPECT_EQ(mwmp::requiredModVersion(required[0]), "CRC32 00001234 +1");
        required[0].files[1].hashes.resize(1);
        EXPECT_EQ(mwmp::requiredModVersion(required[0]), "CRC32 00001234");
        required[0].version = "21.10";
        EXPECT_EQ(mwmp::requiredModVersion(required[0]), "21.10");
        required[0].version.clear();
        required[0].files[1].hashes.clear();
        EXPECT_EQ(mwmp::requiredModVersion(required[0]), "");
    }

    TEST(TES3MPRequiredModsTest, truncatedListsAreInvalid)
    {
        PreInitData sent;
        sent.requiredMods = tamrielData();
        const Bytes bytes = writePreInit(sent);
        for (std::size_t removed = 1; removed < 12; ++removed)
        {
            PreInitData received;
            EXPECT_FALSE(readPreInit(truncated(bytes, removed), received)) << removed;
        }
    }

    TEST(TES3MPRequiredModsTest, oversizedCountsAreInvalid)
    {
        // A modified server announcing more mods than the bounds allow: refused without allocating them
        RakNet::BitStream stream;
        unsigned char header[9] = { 0 };
        stream.Write(reinterpret_cast<const char*>(header), sizeof(header));
        stream.Write(uint32_t(0)); // no data file checksums
        stream.Write(uint32_t(0)); // no Lua files
        stream.Write(uint32_t(mwmp::RequiredModLimits::maxMods + 1));
        PreInitData received;
        EXPECT_FALSE(readPreInit(toBytes(stream), received));
        EXPECT_TRUE(received.requiredMods.empty());

        RakNet::BitStream stream2;
        stream2.Write(reinterpret_cast<const char*>(header), sizeof(header));
        stream2.Write(uint32_t(0));
        stream2.Write(uint32_t(0xFFFFFFFFu)); // Lua files: more than the bytes left
        PreInitData received2;
        EXPECT_FALSE(readPreInit(toBytes(stream2), received2));
        EXPECT_TRUE(received2.luaFiles.empty());
    }

    TEST(TES3MPRequiredModsTest, checkFindsMissingAndDifferentFiles)
    {
        const RequiredModList required = tamrielData();
        std::vector<LoadedFile> loaded = { { "tamriel_data.ESM", 1u }, { "Tamriel_Data.omwscripts", 0x5678u } };
        EXPECT_TRUE(mwmp::checkRequiredMods(required, loaded).empty()); // case ignored, accepted hash

        loaded[1].second = 0x9999u;
        auto problems = mwmp::checkRequiredMods(required, loaded);
        ASSERT_EQ(problems.size(), 1u);
        EXPECT_EQ(problems[0].kind, RequiredModProblem::DifferentVersion);
        EXPECT_EQ(problems[0].file, "Tamriel_Data.omwscripts");

        loaded.erase(loaded.begin());
        problems = mwmp::checkRequiredMods(required, loaded);
        ASSERT_EQ(problems.size(), 2u);
        EXPECT_EQ(problems[0].kind, RequiredModProblem::Missing);
        EXPECT_EQ(problems[0].file, "Tamriel_Data.esm");
        EXPECT_EQ(mwmp::describeRequiredModProblems(required, problems),
            "Tamriel Data: Tamriel_Data.esm missing\nTamriel Data: different version of Tamriel_Data.omwscripts");
        EXPECT_TRUE(mwmp::isRequiredModFile(required, "TAMRIEL_DATA.omwscripts"));
        EXPECT_FALSE(mwmp::isRequiredModFile(required, "Extra.omwscripts"));
    }

    TEST(TES3MPRequiredModsTest, typesOfAModComeFromItsFiles)
    {
        EXPECT_EQ(mwmp::contentFileType("Tamriel_Data.esm"), "ESM");
        EXPECT_EQ(mwmp::contentFileType("My.Mod.OMWScripts"), "Lua");
        EXPECT_EQ(mwmp::contentFileType("noextension"), "");
        EXPECT_EQ(mwmp::contentFileTypes({ "b.omwscripts", "a.esp", "c.ESP" }), "ESP + Lua");
        EXPECT_EQ(mwmp::contentFileTypes({}), "");
    }
}
