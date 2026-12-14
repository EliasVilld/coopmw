#include <components/openmw-mp/Master/ServerDetails.hpp>

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace
{
    using mwmp::ServerDetails;

    ServerDetails sample()
    {
        ServerDetails details;
        details.version = "0.9.0";
        details.protocol = 14;
        details.name = "Bench | server";
        details.description = std::string(1000, 'd') + "|12:end";
        details.gameMode = "Coop";
        details.maxPlayers = 8;
        details.passworded = true;
        details.players = { "Robot", "Second player" };
        details.rules = { { "difficulty", "0" }, { "pvp", "off" } };
        details.mods = { { "Tamriel Data", "9.0", "https://example.invalid/td", "ESM" },
            { "Example Lua", "", "", "ESP + Lua" } };
        return details;
    }

    std::string assemble(const std::string& data, unsigned& generation)
    {
        std::string out;
        unsigned pages = ServerDetails::pageCount(data);
        for (unsigned i = 0; i < pages; ++i)
        {
            unsigned page = 0;
            unsigned count = 0;
            std::string chunk;
            EXPECT_TRUE(ServerDetails::readPage(ServerDetails::page(data, i), generation, page, count, chunk));
            EXPECT_EQ(page, i);
            EXPECT_EQ(count, pages);
            out += chunk;
        }
        return out;
    }

    TEST(TES3MPServerDetailsTest, writtenDetailsAreReadBackThroughPages)
    {
        const ServerDetails details = sample();
        const std::string data = details.write();
        EXPECT_GT(ServerDetails::pageCount(data), 1u);

        unsigned generation = 0;
        const std::string assembled = assemble(data, generation);
        EXPECT_EQ(generation, ServerDetails::generation(data));

        ServerDetails read;
        ASSERT_TRUE(read.read(assembled));
        EXPECT_EQ(read.version, details.version);
        EXPECT_EQ(read.protocol, details.protocol);
        EXPECT_EQ(read.name, details.name);
        EXPECT_EQ(read.description, details.description);
        EXPECT_EQ(read.gameMode, details.gameMode);
        EXPECT_EQ(read.maxPlayers, details.maxPlayers);
        EXPECT_TRUE(read.passworded);
        EXPECT_EQ(read.players, details.players);
        EXPECT_EQ(read.rules, details.rules);
        EXPECT_EQ(read.mods, details.mods);
    }

    TEST(TES3MPServerDetailsTest, everyPageStaysUnderTheOfflineDataLimit)
    {
        ServerDetails details = sample();
        details.description = std::string(ServerDetails::DESCRIPTION_MAX + 50, 'x');
        details.players.assign(ServerDetails::PLAYERS_MAX + 10, std::string(ServerDetails::PLAYER_NAME_MAX + 5, 'p'));
        details.rules.assign(ServerDetails::RULES_MAX + 3,
            { std::string(ServerDetails::RULE_KEY_MAX + 1, 'k'), std::string(ServerDetails::RULE_VALUE_MAX + 1, 'v') });
        details.mods.assign(ServerDetails::MODS_MAX + 2,
            { std::string(ServerDetails::MOD_NAME_MAX + 1, 'n'), std::string(ServerDetails::MOD_VERSION_MAX + 1, 'v'),
                std::string(ServerDetails::MOD_LINK_MAX + 1, 'l'), std::string(ServerDetails::MOD_TYPE_MAX + 1, 't') });
        const std::string data = details.write();
        ASSERT_LE(data.size(), static_cast<std::size_t>(ServerDetails::PAGES_MAX) * ServerDetails::CHUNK_MAX);
        for (unsigned i = 0; i < ServerDetails::pageCount(data); ++i)
            EXPECT_LT(ServerDetails::page(data, i).size() + 1, 400u); // + the message identifier

        unsigned generation = 0;
        ServerDetails read;
        ASSERT_TRUE(read.read(assemble(data, generation)));
        EXPECT_EQ(read.description.size(), ServerDetails::DESCRIPTION_MAX);
        EXPECT_EQ(read.players.size(), ServerDetails::PLAYERS_MAX);
        EXPECT_EQ(read.rules.size(), ServerDetails::RULES_MAX);
        EXPECT_EQ(read.mods.size(), ServerDetails::MODS_MAX);
        EXPECT_EQ(read.mods[0].link.size(), ServerDetails::MOD_LINK_MAX);
        EXPECT_EQ(read.mods[0].type.size(), ServerDetails::MOD_TYPE_MAX);
    }

    TEST(TES3MPServerDetailsTest, utf8IsCutOnACharacterBoundary)
    {
        const std::string text = "a\xC3\xA9"; // "a" then a two-byte character
        EXPECT_EQ(ServerDetails::cutUtf8(text, 2), "a");
        EXPECT_EQ(ServerDetails::cutUtf8(text, 3), text);
    }

    TEST(TES3MPServerDetailsTest, malformedDetailsAreRefused)
    {
        const std::string data = sample().write();
        ServerDetails read;
        read.name = "kept";
        EXPECT_FALSE(read.read(data.substr(0, data.size() - 1))); // cut
        EXPECT_FALSE(read.read(data + "1:x")); // trailing bytes
        EXPECT_FALSE(read.read("99999:0.9.0")); // length past the end
        EXPECT_FALSE(read.read("5:0.9.0" "2:14" "0:" "0:" "0:" "1:8" "1:1" "3:999")); // too many players
        EXPECT_FALSE(read.read("5:0.9.0" "2:14" "0:" "0:" "0:" "1:8" "1:7" "1:0" "1:0")); // passworded not 0 or 1
        EXPECT_FALSE(read.read("33:" + std::string(33, 'v'))); // version too long
        EXPECT_FALSE(read.read(std::string(ServerDetails::PAGES_MAX * ServerDetails::CHUNK_MAX + 1, '1')));
        const std::string head = "5:0.9.0" "2:14" "0:" "0:" "0:" "1:8" "1:0" "1:0" "1:0";
        EXPECT_FALSE(read.read(head + "1:1" "3:Mod" "0:" "0:")); // a server that gives no type
        EXPECT_FALSE(read.read(head + "1:1" "3:Mod" "0:" "0:" "49:" + std::string(49, 't'))); // type too long
        EXPECT_EQ(read.name, "kept");
        EXPECT_TRUE(read.read(head + "1:1" "3:Mod" "0:" "0:" "3:Lua"));
        EXPECT_EQ(read.mods[0].type, "Lua");
        EXPECT_TRUE(read.read("5:0.9.0" "2:14" "0:" "0:" "0:" "1:8" "1:0" "1:0" "1:0" "1:0"));
        EXPECT_EQ(read.name, "");
    }

    TEST(TES3MPServerDetailsTest, malformedPagesAndRequestsAreRefused)
    {
        unsigned generation = 0;
        unsigned page = 0;
        unsigned pages = 0;
        std::string chunk;
        EXPECT_FALSE(ServerDetails::readPage("TES3MP|0.9.0|14", generation, page, pages, chunk));
        EXPECT_FALSE(ServerDetails::readPage("TES3MP_DETAILS|1|2|2|x", generation, page, pages, chunk)); // page >= pages
        EXPECT_FALSE(ServerDetails::readPage("TES3MP_DETAILS|1|0|129|x", generation, page, pages, chunk)); // too many
        EXPECT_FALSE(ServerDetails::readPage("TES3MP_DETAILS|1|0|2|short", generation, page, pages, chunk)); // not full
        EXPECT_FALSE(ServerDetails::readPage("TES3MP_DETAILS|99999999999|0|1|x", generation, page, pages, chunk));
        EXPECT_FALSE(ServerDetails::readPage("TES3MP_DETAILS|1|0|1|" + std::string(301, 'x'), generation, page, pages, chunk));
        EXPECT_TRUE(ServerDetails::readPage("TES3MP_DETAILS|7|1|2|end", generation, page, pages, chunk));
        EXPECT_EQ(generation, 7u);
        EXPECT_EQ(page, 1u);
        EXPECT_EQ(pages, 2u);
        EXPECT_EQ(chunk, "end");

        EXPECT_TRUE(ServerDetails::readRequest(ServerDetails::request(3), page));
        EXPECT_EQ(page, 3u);
        EXPECT_FALSE(ServerDetails::readRequest("TES3MP_DETAILS?|128", page));
        EXPECT_FALSE(ServerDetails::readRequest("TES3MP_DETAILS?|", page));
        EXPECT_FALSE(ServerDetails::readRequest("TES3MP_DETAILS?|1x", page));
        EXPECT_FALSE(ServerDetails::readRequest("TES3MP|1", page));
        EXPECT_TRUE(ServerDetails::page("", 1).empty());
    }
}
