#ifndef OPENMW_BACKUP_HPP
#define OPENMW_BACKUP_HPP

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// Backups of the world of a server: copies of the folder data of its home, in its folder backups. Each is a folder named
// by its date, with the copy and a list of what it holds, written last: a copy without its list is not finished.
namespace mwmp::control
{
    // Held by the server while it runs, or by a tool that changes its data. It ends with the process, however it ends.
    class HomeLock
    {
    public:
        explicit HomeLock(const std::filesystem::path& home);
        ~HomeLock();

        // Whether another process holds it
        bool isTaken() const;

    private:
        struct Impl;
        std::unique_ptr<Impl> mImpl;
    };

    // Why a backup was made, the end of its name: those of a kind are pruned together
    enum class BackupKind
    {
        Manual,
        Start, // before the server starts
        Restore, // before another one is restored
    };

    struct BackupInfo
    {
        std::string name;
        BackupKind kind;
        std::size_t files;
        std::uintmax_t size;
    };

    std::filesystem::path getDataFolder(const std::filesystem::path& home);
    std::filesystem::path getBackupFolder(const std::filesystem::path& home);

    // Every function below throws with the reason if it fails.

    // First step of a backup, while nothing writes in the data: copies them. Returns the name of the backup.
    std::string copyData(const std::filesystem::path& home, BackupKind kind);
    // Second step, at any time
    void finishBackup(const std::filesystem::path& home, std::string_view name);

    // The finished ones, the oldest first
    std::vector<BackupInfo> listBackups(const std::filesystem::path& home);

    // Deletes the oldest of a kind, if there are more than this, and the unfinished ones of another day. Nothing else in
    // the folder is ever deleted.
    std::size_t pruneBackups(const std::filesystem::path& home, BackupKind kind, std::size_t kept);

    // Puts a backup in place of the data, backed up first (its name is returned, empty if there were none). The server
    // must be stopped. If it fails, the data are as they were.
    std::string restoreBackup(const std::filesystem::path& home, std::string_view name);

    // After a restore interrupted while it swapped the folders: the data are put back. Returns whether it was needed.
    bool recoverData(const std::filesystem::path& home);
}

#endif
