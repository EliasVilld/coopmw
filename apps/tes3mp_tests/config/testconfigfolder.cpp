#include <components/openmw-mp/ConfigFolder.hpp>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace
{
    using std::filesystem::path;

#ifdef _WIN32
    const path openmwDefault = L"C:\\Users\\Player\\Documents\\My Games\\OpenMW\\";
    const path ownDefault = L"C:\\Users\\Player\\Documents\\My Games\\TES3MP-0.52\\";
#else
    const path openmwDefault = "/home/player/.config/openmw/";
    const path ownDefault = "/home/player/.config/tes3mp-0.52/";
#endif

    TEST(ConfigFolderTest, openmwDefaultFolderGivesOwnFolder)
    {
        EXPECT_EQ(mwmp::chooseConfigFolder(openmwDefault, openmwDefault, ownDefault), ownDefault);
    }

    TEST(ConfigFolderTest, openmwDefaultWithoutTrailingSeparatorGivesOwnFolder)
    {
#ifdef _WIN32
        const path given = L"C:\\Users\\Player\\Documents\\My Games\\OpenMW";
#else
        const path given = "/home/player/.config/openmw";
#endif
        EXPECT_EQ(mwmp::chooseConfigFolder(given, openmwDefault, ownDefault), ownDefault);
    }

    TEST(ConfigFolderTest, otherFolderIsKept)
    {
#ifdef _WIN32
        const path given = L"D:\\Games\\tes3mp\\client-config";
#else
        const path given = "/srv/tes3mp/client-config";
#endif
        EXPECT_EQ(mwmp::chooseConfigFolder(given, openmwDefault, ownDefault), given);
    }

    TEST(ConfigFolderTest, sameFolderAfterNormalisation)
    {
#ifdef _WIN32
        EXPECT_TRUE(mwmp::isSameFolder(L"C:\\a\\b\\..\\c\\", L"C:\\a\\c"));
        EXPECT_TRUE(mwmp::isSameFolder(L"C:/a/c/", L"C:\\a\\c"));
#else
        EXPECT_TRUE(mwmp::isSameFolder("/a/b/../c/", "/a/c"));
#endif
    }

#ifdef _WIN32
    TEST(ConfigFolderTest, caseIgnoredOnWindows)
    {
        const path given = L"c:\\users\\player\\documents\\my games\\openmw";
        EXPECT_EQ(mwmp::chooseConfigFolder(given, openmwDefault, ownDefault), ownDefault);
    }
#endif

    TEST(ConfigFolderTest, siblingFolderIsNotTheSame)
    {
#ifdef _WIN32
        EXPECT_FALSE(mwmp::isSameFolder(L"C:\\a\\OpenMW2", L"C:\\a\\OpenMW"));
#else
        EXPECT_FALSE(mwmp::isSameFolder("/a/openmw2", "/a/openmw"));
#endif
    }

    TEST(ConfigFolderTest, emptyPaths)
    {
        EXPECT_TRUE(mwmp::isSameFolder(path(), path()));
        EXPECT_FALSE(mwmp::isSameFolder(path(), openmwDefault));
        EXPECT_EQ(mwmp::chooseConfigFolder(path(), openmwDefault, ownDefault), path());
    }

    class SeedConfigFolderTest : public ::testing::Test
    {
    protected:
        path mRoot = std::filesystem::temp_directory_path() / "tes3mp-tests" / "seed-config-folder";
        path mOpenMW = mRoot / "OpenMW";
        path mOwn = mRoot / "TES3MP-0.52";

        static constexpr const char* sOpenMWSettings = "[Video]\nresolution x = 1234\n";
        static constexpr const char* sOwnSettings = "[Video]\nresolution x = 800\n";
        static constexpr const char* sOpenMWConfig = "content=Marker.esp\n";

        void SetUp() override
        {
            std::filesystem::remove_all(mRoot);
            std::filesystem::create_directories(mOpenMW);
            write(mOpenMW / "settings.cfg", sOpenMWSettings);
            write(mOpenMW / "openmw.cfg", sOpenMWConfig);
        }

        void TearDown() override { std::filesystem::remove_all(mRoot); }

        static void write(const path& file, const std::string& text) { std::ofstream(file, std::ios::binary) << text; }

        static std::string read(const path& file)
        {
            std::ifstream stream(file, std::ios::binary);
            return { std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>() };
        }
    };

    TEST_F(SeedConfigFolderTest, firstLaunchCopiesOpenMWFiles)
    {
        EXPECT_EQ(mwmp::seedConfigFolder(mOwn, mOwn, mOpenMW).size(), 2u);
        EXPECT_EQ(read(mOwn / "settings.cfg"), sOpenMWSettings);
        EXPECT_EQ(read(mOwn / "openmw.cfg"), sOpenMWConfig);
        EXPECT_FALSE(std::filesystem::exists(mOwn / "input_v3.xml"));
    }

    TEST_F(SeedConfigFolderTest, laterLaunchCopiesNothing)
    {
        mwmp::seedConfigFolder(mOwn, mOwn, mOpenMW);
        write(mOwn / "settings.cfg", sOwnSettings);
        write(mOpenMW / "input_v3.xml", "<bindings/>");
        EXPECT_TRUE(mwmp::seedConfigFolder(mOwn, mOwn, mOpenMW).empty());
        EXPECT_EQ(read(mOwn / "settings.cfg"), sOwnSettings);
        EXPECT_FALSE(std::filesystem::exists(mOwn / "input_v3.xml"));
    }

    TEST_F(SeedConfigFolderTest, otherFolderIsNeverSeeded)
    {
        const path given = mRoot / "bench";
        EXPECT_TRUE(mwmp::seedConfigFolder(given, mOwn, mOpenMW).empty());
        EXPECT_FALSE(std::filesystem::exists(given));
        EXPECT_FALSE(std::filesystem::exists(mOwn));
    }

    TEST_F(SeedConfigFolderTest, missingOpenMWFolderCopiesNothing)
    {
        std::filesystem::remove_all(mOpenMW);
        EXPECT_TRUE(mwmp::seedConfigFolder(mOwn, mOwn, mOpenMW).empty());
        EXPECT_FALSE(std::filesystem::exists(mOwn));
    }

    TEST_F(SeedConfigFolderTest, copiedConfigDoesNotLeadBackToOpenMW)
    {
        write(mOpenMW / "openmw.cfg",
            "# kept\nconfig=profile\n user-data = \"saves\"\nresources=res\nreplace=config\ncontent=Marker.esp\n"
            "fallback=Weather_A,1=2\n#config=comment\n");
        mwmp::seedConfigFolder(mOwn, mOwn, mOpenMW);
        EXPECT_EQ(read(mOwn / "openmw.cfg"),
            "# kept\ncontent=Marker.esp\nfallback=Weather_A,1=2\n#config=comment\n");
    }

    TEST_F(SeedConfigFolderTest, copiedModFoldersAreFullPaths)
    {
        const std::string mods = (mOpenMW / "mods").make_preferred().string();
        const std::string local = (mOpenMW / "local").make_preferred().string();
        write(mOpenMW / "openmw.cfg",
            "data-local=?userdata?local\r\ndata=mods\r\ndata=\"" + mods + "\"\r\ndata=\"a && b\"\r\n");
        mwmp::seedConfigFolder(mOwn, mOwn, mOpenMW);
        const std::string both = (mOpenMW / "a && b").make_preferred().string();
        EXPECT_EQ(read(mOwn / "openmw.cfg"),
            "data=\"" + mods + "\"\ndata=\"" + mods + "\"\ndata=\"" + both + "\"\ndata=\"" + local + "\"\n");
    }

    TEST_F(SeedConfigFolderTest, openMWFilesAreUnchanged)
    {
        mwmp::seedConfigFolder(mOwn, mOwn, mOpenMW);
        write(mOwn / "settings.cfg", "changed");
        EXPECT_EQ(read(mOpenMW / "settings.cfg"), sOpenMWSettings);
    }
}

namespace
{
    using std::filesystem::path;

    TEST(ConfigFolderTest, configDirsWithoutRootGiveLocalPathAsRoot)
    {
        std::vector<path> active;
        EXPECT_TRUE(mwmp::readConfigDirsWithoutRoot(true, active, path("server")));
        ASSERT_EQ(active.size(), 1u);
        EXPECT_EQ(active.front(), path("server"));
    }

    TEST(ConfigFolderTest, configDirsWithoutRootKeepExistingRoot)
    {
        std::vector<path> active{ path("global") };
        EXPECT_TRUE(mwmp::readConfigDirsWithoutRoot(true, active, path("server")));
        ASSERT_EQ(active.size(), 1u);
        EXPECT_EQ(active.front(), path("global"));
    }

    TEST(ConfigFolderTest, noConfigDirsWithoutRootChangesNothing)
    {
        std::vector<path> active;
        EXPECT_FALSE(mwmp::readConfigDirsWithoutRoot(false, active, path("server")));
        EXPECT_TRUE(active.empty());
    }
}
