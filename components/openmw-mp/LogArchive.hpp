#ifndef OPENMW_COMPONENTS_OPENMWMP_LOGARCHIVE_HPP
#define OPENMW_COMPONENTS_OPENMWMP_LOGARCHIVE_HPP

#include <cstdint>
#include <filesystem>
#include <string>

namespace mwmp
{
    /*
        tes3mp addition (coop 0.52): keeps the logs and crash dumps of the previous runs. Before a new run writes its
        log, the files left by the previous one go to the "logs" folder next to them, and only the newest archives of
        each kind are kept there.
    */
    namespace LogArchive
    {
        struct Retention
        {
            std::size_t mFiles;
            std::uintmax_t mBytes;
        };

        // Logs: 20 runs, 200 MB at most per kind of log
        constexpr Retention sLogs{ 20, 200ull * 1024 * 1024 };
        // Crash and freeze dumps: 5 of each kind, 1 GB at most
        constexpr Retention sDumps{ 5, 1024ull * 1024 * 1024 };

        // Name of the folder of archives, inside the folder of the logs
        constexpr const char* sFolder = "logs";

        // Moves <file> to <its folder>/logs/<stem>-<last write time><extension>, then keeps the newest archives of
        // that stem and extension. Does nothing when the file does not exist; never throws.
        void archive(const std::filesystem::path& file, const std::string& stem, const Retention& retention);

        // Archives the log of the previous run of an application and the crash or freeze dumps left in its folder
        void archivePreviousRun(const std::filesystem::path& folder, const std::string& logName);

        // Moves the logs of the previous runs of the server (tes3mp-server-<start time>.log, names kept) and its crash
        // dumps to <folder>/logs, then keeps the newest of each kind there
        void archiveServerRuns(const std::filesystem::path& folder);
    }
}

#endif
