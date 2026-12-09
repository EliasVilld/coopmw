#include "LogArchive.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    std::string toNarrow(const fs::path& path)
    {
        const std::u8string text = path.u8string();
        return std::string(text.begin(), text.end());
    }

    fs::path fromNarrow(const std::string& text)
    {
        return fs::path(std::u8string(text.begin(), text.end()));
    }

    bool startsWith(const std::string& text, const std::string& prefix)
    {
        return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
    }

    bool endsWith(const std::string& text, const std::string& suffix)
    {
        return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
    }

    // Last write time of the file, local time, as in the names of the logs of the server
    std::string timestamp(const fs::path& file)
    {
        std::error_code error;
        const fs::file_time_type written = fs::last_write_time(file, error);
        auto time = std::chrono::system_clock::now();
        if (!error)
            time += std::chrono::duration_cast<std::chrono::system_clock::duration>(
                written - fs::file_time_type::clock::now());
        const std::time_t raw = std::chrono::system_clock::to_time_t(time);
        std::tm local{};
#ifdef _WIN32
        localtime_s(&local, &raw);
#else
        localtime_r(&raw, &local);
#endif
        char buffer[32];
        std::strftime(buffer, sizeof(buffer), "%Y-%m-%d-%H_%M_%S", &local);
        return buffer;
    }

    bool isFile(const fs::directory_entry& entry)
    {
        std::error_code error;
        return entry.is_regular_file(error) && !error;
    }

    // Keeps the newest files of <folder> named <prefix>...<suffix>, within the retention (the newest is always kept)
    void prune(const fs::path& folder, const std::string& prefix, const std::string& suffix,
        const mwmp::LogArchive::Retention& retention)
    {
        struct Archive
        {
            fs::path mPath;
            fs::file_time_type mWritten;
            std::uintmax_t mSize;
        };
        std::vector<Archive> archives;
        std::error_code error;
        for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        {
            const std::string name = toNarrow(it->path().filename());
            if (!isFile(*it) || !startsWith(name, prefix) || !endsWith(name, suffix))
                continue;
            std::error_code fileError;
            Archive archive{ it->path(), fs::last_write_time(it->path(), fileError), 0 };
            archive.mSize = fs::file_size(it->path(), fileError);
            if (!fileError)
                archives.push_back(archive);
        }
        std::sort(archives.begin(), archives.end(),
            [](const Archive& a, const Archive& b) { return a.mWritten > b.mWritten; });
        std::uintmax_t total = 0;
        for (std::size_t i = 0; i < archives.size(); ++i)
        {
            total += archives[i].mSize;
            if (i > 0 && (i >= retention.mFiles || total > retention.mBytes))
            {
                std::error_code removeError;
                fs::remove(archives[i].mPath, removeError);
            }
        }
    }

    // Moves <file> to <folder>/<name>, with -2, -3... before the extension when the name is taken
    bool moveTo(const fs::path& file, const fs::path& folder, const std::string& stem, const std::string& extension)
    {
        std::error_code error;
        fs::create_directories(folder, error);
        if (error)
            return false;
        fs::path target = folder / fromNarrow(stem + extension);
        for (int i = 2; fs::exists(target, error) && i < 100; ++i)
            target = folder / fromNarrow(stem + "-" + std::to_string(i) + extension);
        fs::rename(file, target, error);
        return !error;
    }
}

void mwmp::LogArchive::archive(const fs::path& file, const std::string& stem, const Retention& retention)
{
    try
    {
        std::error_code error;
        if (!fs::is_regular_file(file, error) || error)
            return;
        const std::string extension = toNarrow(file.extension());
        const fs::path folder = file.parent_path() / sFolder;
        if (moveTo(file, folder, stem + "-" + timestamp(file), extension))
            prune(folder, stem + "-", extension, retention);
    }
    catch (const std::exception&)
    {
        // A log that can't be archived is written over, as before: never a reason not to start
    }
}

void mwmp::LogArchive::archivePreviousRun(const fs::path& folder, const std::string& logName)
{
    archive(folder / fromNarrow(logName), toNarrow(fromNarrow(logName).stem()), sLogs);

    // Crash and freeze dumps have a fixed name: the next crash would write over them
    std::vector<fs::path> dumps;
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
    {
        const std::string name = toNarrow(it->path().filename());
        if (isFile(*it) && (endsWith(name, "-crash.dmp") || endsWith(name, "-freeze.dmp")))
            dumps.push_back(it->path());
    }
    for (const fs::path& dump : dumps)
        archive(dump, toNarrow(dump.stem()), sDumps);
}

void mwmp::LogArchive::archiveServerRuns(const fs::path& folder)
{
    try
    {
        const std::string prefix = "tes3mp-server-";
        const fs::path archives = folder / sFolder;
        std::vector<fs::path> logs;
        std::vector<fs::path> dumps;
        std::error_code error;
        for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        {
            const std::string name = toNarrow(it->path().filename());
            if (!isFile(*it))
                continue;
            if (startsWith(name, prefix) && endsWith(name, ".log"))
                logs.push_back(it->path());
            else if (endsWith(name, ".dmp"))
                dumps.push_back(it->path());
        }
        // The logs are already named after the start of their run: names kept
        for (const fs::path& log : logs)
            moveTo(log, archives, toNarrow(log.stem()), ".log");
        if (!logs.empty())
            prune(archives, prefix, ".log", sLogs);
        // Breakpad names its dumps with a unique id: renamed after the time of the crash, so they can be sorted
        for (const fs::path& dump : dumps)
            moveTo(dump, archives, "tes3mp-server-crash-" + timestamp(dump), ".dmp");
        if (!dumps.empty())
            prune(archives, "tes3mp-server-crash-", ".dmp", sDumps);
    }
    catch (const std::exception&)
    {
    }
}
