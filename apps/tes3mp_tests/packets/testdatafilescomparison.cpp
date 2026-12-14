#include <components/openmw-mp/DataFilesComparison.hpp>

#include <gtest/gtest.h>

#include <string>

namespace
{
    using mwmp::compareDataFiles;
    using mwmp::DataFileHashes;
    using mwmp::DataFileLine;
    using State = mwmp::DataFileLine::State;

    // "file:state:serverPlace:ownPlace" per line, joined by spaces
    std::string describe(const std::vector<DataFileLine>& lines)
    {
        std::string text;
        for (const DataFileLine& line : lines)
        {
            const char* state = "loaded";
            switch (line.state)
            {
                case State::Loaded:
                    break;
                case State::Missing:
                    state = "missing";
                    break;
                case State::Different:
                    state = "different";
                    break;
                case State::Misplaced:
                    state = "misplaced";
                    break;
                case State::Extra:
                    state = "extra";
                    break;
            }
            text += (text.empty() ? "" : " ") + line.file + ":" + state + ":" + std::to_string(line.serverPlace) + ":"
                + std::to_string(line.ownPlace);
        }
        return text;
    }

    const DataFileHashes SERVER = { { "Morrowind.esm", { 0x1u } }, { "Tribunal.esm", { 0x2u } },
        { "Bloodmoon.esm", { 0x3u } }, { "Patch.esp", {} } };

    TEST(TES3MPDataFilesComparisonTest, sameListMatches)
    {
        const DataFileHashes own = { { "morrowind.esm", { 0x1u } }, { "Tribunal.esm", { 0x2u } },
            { "Bloodmoon.esm", { 0x3u } }, { "Patch.esp", { 0x99u } } };
        const auto lines = compareDataFiles(own, SERVER);
        EXPECT_TRUE(mwmp::dataFilesMatch(lines));
        EXPECT_EQ(describe(lines),
            "Morrowind.esm:loaded:1:1 Tribunal.esm:loaded:2:2 Bloodmoon.esm:loaded:3:3 Patch.esp:loaded:4:4");
    }

    TEST(TES3MPDataFilesComparisonTest, missingExtraAndDifferent)
    {
        const DataFileHashes own = { { "Morrowind.esm", { 0x1u } }, { "Mine.esp", { 0x5u } },
            { "Tribunal.esm", { 0x7u } }, { "Patch.esp", { 0x99u } } };
        const auto lines = compareDataFiles(own, SERVER);
        EXPECT_FALSE(mwmp::dataFilesMatch(lines));
        EXPECT_EQ(describe(lines),
            "Morrowind.esm:loaded:1:1 Tribunal.esm:different:2:3 Bloodmoon.esm:missing:3:0 Patch.esp:loaded:4:4 "
            "Mine.esp:extra:0:2");
    }

    TEST(TES3MPDataFilesComparisonTest, swappedFilesMoveTheFewest)
    {
        const DataFileHashes own = { { "Morrowind.esm", { 0x1u } }, { "Bloodmoon.esm", { 0x3u } },
            { "Tribunal.esm", { 0x2u } }, { "Patch.esp", { 0x99u } } };
        const auto lines = compareDataFiles(own, SERVER);
        EXPECT_FALSE(mwmp::dataFilesMatch(lines));
        // one of the two swapped files moves, the others stay
        EXPECT_EQ(describe(lines),
            "Morrowind.esm:loaded:1:1 Tribunal.esm:misplaced:2:3 Bloodmoon.esm:loaded:3:2 Patch.esp:loaded:4:4");
    }

    TEST(TES3MPDataFilesComparisonTest, linesNameTheirRequiredMod)
    {
        const mwmp::RequiredModList mods = { { "Big Patch", "https://example.invalid/patch",
            { { "patch.esp", {} } }, "" } };
        const DataFileHashes own = { { "Morrowind.esm", { 0x1u } }, { "Tribunal.esm", { 0x2u } },
            { "Bloodmoon.esm", { 0x3u } } };
        const auto lines = compareDataFiles(own, SERVER, mods);
        ASSERT_EQ(lines.size(), 4u);
        EXPECT_EQ(lines[3].state, State::Missing);
        EXPECT_EQ(lines[3].mod, 0u);
        EXPECT_EQ(lines[0].mod, SIZE_MAX);
    }

    TEST(TES3MPDataFilesComparisonTest, requiredLuaFilesComeLastWithTheirState)
    {
        const mwmp::RequiredModList mods = { { "Big Patch", "", { { "patch.esp", {} }, { "patch.omwscripts", {} } }, "" },
            { "Lua Only", "", { { "only.omwscripts", { 0x10u } } }, "" },
            { "Lua Loaded", "", { { "Loaded.omwscripts", { 0x20u } } }, "" } };
        const DataFileHashes own = { { "Morrowind.esm", { 0x1u } }, { "Tribunal.esm", { 0x2u } },
            { "Bloodmoon.esm", { 0x3u } }, { "Patch.esp", { 0x99u } } };
        const auto lines = compareDataFiles(
            own, SERVER, mods, { { "only.omwscripts", 0x11u }, { "loaded.omwscripts", 0x20u }, { "mine.omwscripts", 1u } });
        EXPECT_FALSE(mwmp::dataFilesMatch(lines));
        EXPECT_EQ(describe(lines),
            "Morrowind.esm:loaded:1:1 Tribunal.esm:loaded:2:2 Bloodmoon.esm:loaded:3:3 Patch.esp:loaded:4:4 "
            "patch.omwscripts:missing:0:0 only.omwscripts:different:0:0 Loaded.omwscripts:loaded:0:0");
        EXPECT_EQ(lines[4].mod, 0u);
        EXPECT_EQ(lines[5].mod, 1u);
    }
}
