#ifndef OPENMW_MWMP_INSTALLEDFILESWATCH_HPP
#define OPENMW_MWMP_INSTALLEDFILESWATCH_HPP

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <future>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <components/files/collections.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/openmw-mp/DataFilesComparison.hpp>

namespace mwmp
{
    // Follows some files of the data folders while the game runs: a mod is often installed while the refusal of a
    // server is on screen. The reading is done in another thread
    class InstalledFilesWatch
    {
    public:
        // known: the folders as read when the game started; names: the files to watch
        void start(const Files::Collections& known, std::vector<std::string> names);
        // Each frame; true once when a watched file came, went or changed (and is no longer being written)
        bool poll();
        const Files::Collections& files() const { return *mFiles; }
        bool started() const { return mFiles != nullptr; }
        // The checksums of the loaded files, with those of the files changed since start()
        DataFileHashes checksums(const DataFileHashes& loaded) const;

    private:
        struct Stamp
        {
            std::uintmax_t size = 0;
            std::filesystem::file_time_type time;
            bool operator==(const Stamp&) const = default;
        };
        template <class T>
        using ByFile = std::map<std::string, T, Misc::StringUtils::CiComp>;
        struct Look
        {
            std::shared_ptr<Files::Collections> files;
            ByFile<Stamp> stamps;
            ByFile<std::uint32_t> checksums;
            bool complete = false; // false: still being written, or not readable yet
        };
        static ByFile<Stamp> readStamps(const Files::Collections& files, const std::vector<std::string>& names);
        Look look() const;

        std::vector<std::string> mNames;
        std::shared_ptr<const Files::Collections> mFiles;
        ByFile<Stamp> mStart, mShown, mLast;
        ByFile<std::uint32_t> mChecksums;
        std::chrono::steady_clock::time_point mNextLook;
        std::future<Look> mLook; // last: waits for its thread before the rest goes away
    };
}

#endif
