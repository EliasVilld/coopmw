#include <components/openmw-mp/ConfigFolder.hpp>

#include <gtest/gtest.h>

#include <filesystem>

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
}
