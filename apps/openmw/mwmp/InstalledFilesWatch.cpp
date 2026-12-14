#include "InstalledFilesWatch.hpp"

#include <algorithm>
#include <fstream>

#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/Utils.hpp>

namespace mwmp
{
    namespace
    {
        constexpr std::chrono::seconds LOOK_INTERVAL(1);

        const std::filesystem::path* find(const Files::Collections& files, const std::string& name)
        {
            const std::string extension = std::filesystem::path(name).extension().string();
            if (extension.empty())
                return nullptr;
            for (const auto& [file, path] : files.getCollection(extension.substr(1)))
                if (Misc::StringUtils::ciEqual(file, name))
                    return &path;
            return nullptr;
        }
    }

    InstalledFilesWatch::ByFile<InstalledFilesWatch::Stamp> InstalledFilesWatch::readStamps(
        const Files::Collections& files, const std::vector<std::string>& names)
    {
        ByFile<Stamp> stamps;
        for (const std::string& name : names)
        {
            const std::filesystem::path* path = find(files, name);
            if (path == nullptr)
                continue;
            std::error_code error;
            Stamp stamp;
            stamp.size = std::filesystem::file_size(*path, error);
            if (!error)
                stamp.time = std::filesystem::last_write_time(*path, error);
            if (!error)
                stamps.emplace(name, stamp);
        }
        return stamps;
    }

    void InstalledFilesWatch::start(const Files::Collections& known, std::vector<std::string> names)
    {
        if (mLook.valid())
            mLook.get(); // it reads the members
        mNames = std::move(names);
        mFiles = std::make_shared<Files::Collections>(known);
        mStart = mShown = mLast = readStamps(*mFiles, mNames);
        mChecksums.clear();
        mNextLook = std::chrono::steady_clock::now();
    }

    InstalledFilesWatch::Look InstalledFilesWatch::look() const
    {
        Look result;
        result.files = std::make_shared<Files::Collections>(mFiles->getPaths());
        result.stamps = readStamps(*result.files, mNames);
        // seen the same twice: no longer being written
        if (result.stamps == mShown || result.stamps != mLast)
            return result;
        for (const auto& [name, stamp] : result.stamps)
        {
            const auto started = mStart.find(name);
            if (started != mStart.end() && started->second == stamp)
                continue;
            const auto shown = mShown.find(name);
            const auto known = mChecksums.find(name);
            if (shown != mShown.end() && shown->second == stamp && known != mChecksums.end())
            {
                result.checksums.emplace(name, known->second);
                continue;
            }
            const std::filesystem::path* path = find(*result.files, name);
            if (path == nullptr || !std::ifstream(*path, std::ios::binary))
                return result;
            result.checksums.emplace(name, Utils::crc32Checksum(path->string()));
        }
        result.complete = true;
        return result;
    }

    bool InstalledFilesWatch::poll()
    {
        if (mFiles == nullptr)
            return false;
        const auto now = std::chrono::steady_clock::now();
        if (!mLook.valid())
        {
            if (now >= mNextLook)
                mLook = std::async(std::launch::async, [this] { return look(); });
            return false;
        }
        if (mLook.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return false;
        mNextLook = now + LOOK_INTERVAL;
        try
        {
            Look result = mLook.get();
            mLast = result.stamps;
            if (!result.complete)
                return false;
            mFiles = std::move(result.files);
            mShown = std::move(result.stamps);
            mChecksums = std::move(result.checksums);
            return true;
        }
        catch (const std::exception& e) // a folder removed meanwhile
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Installed files not read: %s", e.what());
            return false;
        }
    }

    DataFileHashes InstalledFilesWatch::checksums(const DataFileHashes& loaded) const
    {
        DataFileHashes result;
        for (const auto& own : loaded)
        {
            const auto start = mStart.find(own.first), shown = mShown.find(own.first);
            const bool same = start == mStart.end() ? shown == mShown.end()
                                                    : shown != mShown.end() && shown->second == start->second;
            if (same)
                result.push_back(own);
        }
        for (const auto& [name, checksum] : mChecksums)
            result.push_back({ name, { checksum } });
        return result;
    }
}
