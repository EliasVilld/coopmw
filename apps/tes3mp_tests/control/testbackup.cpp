#include <components/openmw-mp/Control/Backup.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace
{
    namespace control = mwmp::control;
    namespace fs = std::filesystem;
    using control::BackupKind;

    struct BackupTest : testing::Test
    {
        const fs::path mHome = fs::temp_directory_path() / "tes3mp-test-backup" / "home";
        const fs::path mOutside = mHome.parent_path() / "outside";

        void SetUp() override
        {
            fs::remove_all(mHome.parent_path());
            fs::create_directories(mHome / "data" / "map");
            write(mHome / "data" / "banlist.json", "{}");
            write(mHome / "data" / "player" / fs::path(u8"Zo\xC3\xA9.json"), "first");
            write(mOutside / "secret.txt", "secret");
        }

        void TearDown() override { fs::remove_all(mHome.parent_path()); }

        static void write(const fs::path& file, const std::string& content)
        {
            fs::create_directories(file.parent_path());
            std::ofstream(file, std::ios::binary) << content;
        }

        static std::string read(const fs::path& file)
        {
            std::ifstream stream(file, std::ios::binary);
            return { std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>() };
        }

        fs::path player() const { return mHome / "data" / "player" / fs::path(u8"Zo\xC3\xA9.json"); }
        fs::path folder(const std::string& name) const { return mHome / "backups" / name; }

        std::string backup(BackupKind kind = BackupKind::Manual) const
        {
            const std::string name = control::copyData(mHome, kind);
            control::finishBackup(mHome, name);
            return name;
        }

        // A link to a folder that needs no right on Windows
        static bool makeLink(const fs::path& link, const fs::path& target)
        {
#ifdef _WIN32
            const std::string command
                = "cmd /c mklink /J \"" + link.string() + "\" \"" + target.string() + "\" >nul 2>nul";
            return std::system(command.c_str()) == 0;
#else
            std::error_code error;
            fs::create_directory_symlink(target, link, error);
            return !error;
#endif
        }

        void expectRestoreFails(const std::string& name) const
        {
            EXPECT_ANY_THROW(control::restoreBackup(mHome, name)) << name;
            EXPECT_EQ(read(player()), "second");
        }
    };

    TEST_F(BackupTest, restoresWhatWasThere)
    {
        const std::string name = backup();
        write(player(), "second");
        write(mHome / "data" / "player" / "New.json", "new");
        fs::remove_all(mHome / "data" / "map");

        const std::string saved = control::restoreBackup(mHome, name);
        EXPECT_EQ(read(player()), "first");
        EXPECT_FALSE(fs::exists(mHome / "data" / "player" / "New.json"));
        EXPECT_TRUE(fs::is_directory(mHome / "data" / "map"));
        EXPECT_FALSE(fs::exists(mHome / "data.previous"));
        EXPECT_FALSE(fs::exists(mHome / "data.restoring"));

        // The data that were replaced are not lost
        control::restoreBackup(mHome, saved);
        EXPECT_EQ(read(player()), "second");
        EXPECT_EQ(read(mHome / "data" / "player" / "New.json"), "new");
    }

    TEST_F(BackupTest, copiesOnlyData)
    {
        write(mHome / "data" / "control.token", "token");
        write(mHome / "data" / "world" / "world.json.tmp", "half");
        write(mHome / "scripts" / "config.lua", "script");
        const std::string name = backup();
        for (const auto& entry : fs::recursive_directory_iterator(folder(name)))
        {
            EXPECT_NE(entry.path().filename(), "control.token");
            EXPECT_NE(entry.path().extension(), ".tmp");
            EXPECT_NE(entry.path().filename(), "config.lua");
        }
    }

    TEST_F(BackupTest, unfinishedIsNotListedNorRestored)
    {
        const std::string name = control::copyData(mHome, BackupKind::Manual);
        EXPECT_TRUE(control::listBackups(mHome).empty());
        write(player(), "second");
        expectRestoreFails(name);
        expectRestoreFails(name + ".unfinished");
    }

    TEST_F(BackupTest, refusesOtherNames)
    {
        const std::string name = backup();
        write(player(), "second");
        fs::copy(folder(name), mOutside / name, fs::copy_options::recursive);
        for (const std::string other : { std::string(), std::string("."), std::string(".."), "../../outside/" + name,
                 "..\\..\\outside\\" + name, name + "/..", name + "/../" + name, (mOutside / name).string(),
                 std::string("2026-01-01_00-00-00") })
            expectRestoreFails(other);
    }

    TEST_F(BackupTest, refusesDamagedBackup)
    {
        const std::string changed = backup();
        const std::string missing = backup();
        const std::string added = backup();
        const std::string cut = backup();
        write(player(), "second");
        write(folder(changed) / "data" / "banlist.json", "[]");
        fs::remove(folder(missing) / "data" / "banlist.json");
        write(folder(added) / "data" / "more.json", "more");
        fs::resize_file(folder(cut) / "backup.txt", fs::file_size(folder(cut) / "backup.txt") - 4);
        for (const std::string& name : { changed, missing, added, cut })
            expectRestoreFails(name);
    }

    TEST_F(BackupTest, refusesListThatNamesOtherFiles)
    {
        const std::string name = backup();
        write(player(), "second");
        std::string list = read(folder(name) / "backup.txt");
        list.insert(list.rfind("end"), "file " + std::string(64, '0') + " 6 ../../../outside/secret.txt\n");
        write(folder(name) / "backup.txt", list);
        expectRestoreFails(name);
        EXPECT_EQ(read(mOutside / "secret.txt"), "secret");
    }

    TEST_F(BackupTest, followsNoLink)
    {
        const std::string name = backup();
        write(player(), "second");
        if (!makeLink(folder(name) / "data" / "link", mOutside))
            GTEST_SKIP() << "no link can be made here";
        expectRestoreFails(name);

        ASSERT_TRUE(makeLink(mHome / "data" / "link", mOutside));
        EXPECT_ANY_THROW(backup());

        // A link to a backup, or in place of a folder that a restore uses
        fs::remove(mHome / "data" / "link");
        const std::string other = backup();
        fs::rename(folder(other), mOutside / other);
        ASSERT_TRUE(makeLink(folder(other), mOutside / other));
        expectRestoreFails(other);
        EXPECT_EQ(control::pruneBackups(mHome, BackupKind::Manual, 0), 1u);
        EXPECT_TRUE(fs::exists(mOutside / other / "backup.txt"));

        const std::string good = backup();
        ASSERT_TRUE(makeLink(mHome / "data.restoring", mOutside));
        expectRestoreFails(good);
        EXPECT_EQ(read(mOutside / "secret.txt"), "secret");
    }

    TEST_F(BackupTest, prunesOnlyOldBackupsOfTheKind)
    {
        const std::string start = backup(BackupKind::Start);
        const std::string first = backup();
        const std::string second = backup();
        const std::string third = backup();
        write(mHome / "backups" / "notes.txt", "mine");
        write(mHome / "backups" / "my copy" / "data" / "banlist.json", "mine");
        write(mHome / "backups" / "2020-01-01_00-00-00" / "data" / "banlist.json", "not finished, or not ours");
        const std::string recent = control::copyData(mHome, BackupKind::Manual) + ".unfinished";
        const fs::path old = folder("2020-01-01_00-00-00.unfinished");
        write(old / "data" / "banlist.json", "interrupted");
        fs::last_write_time(old, fs::file_time_type::clock::now() - std::chrono::hours(48));

        EXPECT_EQ(control::pruneBackups(mHome, BackupKind::Manual, 2), 1u);
        EXPECT_FALSE(fs::exists(folder(first)));
        EXPECT_FALSE(fs::exists(old));
        for (const fs::path& kept : { folder(start), folder(second), folder(third), folder(recent),
                 folder("notes.txt"), folder("my copy"), folder("2020-01-01_00-00-00") })
            EXPECT_TRUE(fs::exists(kept)) << kept;
    }

    TEST_F(BackupTest, recoversFromInterruptedSwap)
    {
        const std::string name = backup();
        write(player(), "second");
        fs::rename(mHome / "data", mHome / "data.previous");
        EXPECT_TRUE(control::recoverData(mHome));
        EXPECT_EQ(read(player()), "second");
        EXPECT_FALSE(control::recoverData(mHome));

        // The next restore does it too, and doesn't lose them
        fs::rename(mHome / "data", mHome / "data.previous");
        write(mHome / "data.restoring" / "banlist.json", "half");
        const std::string saved = control::restoreBackup(mHome, name);
        EXPECT_EQ(read(player()), "first");
        EXPECT_EQ(read(folder(saved) / "data" / "player" / fs::path(u8"Zo\xC3\xA9.json")), "second");
    }

#ifdef _WIN32
    TEST_F(BackupTest, keepsDataThatCannotBeMoved)
    {
        const std::string name = backup();
        write(player(), "second");
        {
            // Open without the right to delete or rename it, as other programs do
            std::ifstream open(player());
            EXPECT_ANY_THROW(control::restoreBackup(mHome, name));
        }
        EXPECT_EQ(read(player()), "second");
        control::restoreBackup(mHome, name);
        EXPECT_EQ(read(player()), "first");
    }
#endif

    TEST_F(BackupTest, lockIsHeldByOne)
    {
        {
            const control::HomeLock first(mHome);
            EXPECT_FALSE(first.isTaken());
            const control::HomeLock second(mHome);
            EXPECT_TRUE(second.isTaken());
        }
        const control::HomeLock third(mHome);
        EXPECT_FALSE(third.isTaken());
        // It can't be made: that doesn't mean that it is taken
        const control::HomeLock nowhere(mHome / "nowhere");
        EXPECT_FALSE(nowhere.isTaken());
    }
}
