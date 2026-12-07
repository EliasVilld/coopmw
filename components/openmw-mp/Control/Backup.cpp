#include "Backup.hpp"

#include <components/files/conversion.hpp>

#include <extern/PicoSHA2/picosha2.h>

#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <stdexcept>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace mwmp::control
{
    namespace
    {
        namespace fs = std::filesystem;

        constexpr char listName[] = "backup.txt";
        constexpr char unfinishedSuffix[] = ".unfinished";
        constexpr char listHeader[] = "Backup of a server, 1";

        struct Contents
        {
            struct File
            {
                std::uintmax_t size = 0;
                std::string hash;

                bool operator==(const File&) const = default;
            };

            std::map<std::string, File> files;
            std::set<std::string> folders;

            bool operator==(const Contents&) const = default;
        };

        std::string getSuffix(BackupKind kind)
        {
            switch (kind)
            {
                case BackupKind::Start:
                    return "_start";
                case BackupKind::Restore:
                    return "_before-restore";
                default:
                    return "";
            }
        }

        // The only names that are ours: none can lead out of the folder
        std::optional<BackupKind> parseName(std::string_view name)
        {
            static const std::regex pattern(R"(\d{4}-\d{2}-\d{2}_\d{2}-\d{2}-\d{2}(_start|_before-restore)?(_\d+)?)");
            std::cmatch match;
            if (!std::regex_match(name.data(), name.data() + name.size(), match, pattern))
                return std::nullopt;
            for (const BackupKind kind : { BackupKind::Start, BackupKind::Restore })
                if (match[1].str() == getSuffix(kind))
                    return kind;
            return BackupKind::Manual;
        }

        std::string makeName(BackupKind kind)
        {
            const std::time_t now = std::time(nullptr);
            char text[32];
            std::strftime(text, sizeof(text), "%Y-%m-%d_%H-%M-%S", std::localtime(&now));
            return text + getSuffix(kind);
        }

        bool isLink(const fs::path& path)
        {
#ifdef _WIN32
            // Junctions too
            const DWORD attributes = GetFileAttributesW(path.c_str());
            return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
#else
            return fs::is_symlink(fs::symlink_status(path));
#endif
        }

        std::string hash(const fs::path& path)
        {
            std::ifstream stream(path, std::ios::binary);
            if (!stream)
                throw std::runtime_error("cannot read " + Files::pathToUnicodeString(path));
            std::vector<unsigned char> digest(picosha2::k_digest_size);
            picosha2::hash256(stream, digest.begin(), digest.end());
            return picosha2::bytes_to_hex_string(digest);
        }

        // What isn't data: half-written files, and the key of the control channel if the folders were mixed
        bool isLeftOut(const fs::path& path)
        {
            return path.extension() == ".tmp" || path.filename() == "control.token";
        }

        // Calls it with each file and folder in a folder and its relative path; a link, which could lead anywhere, or
        // anything else is an error
        template <class Function>
        void visit(const fs::path& root, Function&& function)
        {
            if (isLink(root) || !fs::is_directory(root))
                throw std::runtime_error(Files::pathToUnicodeString(root) + " is not a folder");
            for (auto it = fs::recursive_directory_iterator(root); it != fs::recursive_directory_iterator(); ++it)
            {
                const std::string name = Files::pathToUnicodeString(it->path());
                if (isLink(it->path()))
                    throw std::runtime_error(name + " is a link");
                const bool isFolder = it->is_directory();
                if (!isFolder && !it->is_regular_file())
                    throw std::runtime_error(name + " is not a file");
                fs::path relative = it->path().lexically_relative(root);
                std::string relativeName;
                for (const fs::path& part : relative)
                    relativeName += (relativeName.empty() ? "" : "/") + Files::pathToUnicodeString(part);
                if (relativeName.find_first_of("\r\n") != std::string::npos)
                    throw std::runtime_error(name + " has an unusable name");
                function(it->path(), relative, relativeName, isFolder);
            }
        }

        void copyFolder(const fs::path& from, const fs::path& to)
        {
            fs::create_directories(to);
            visit(from, [&](const fs::path& path, const fs::path& relative, const std::string&, bool isFolder) {
                if (isFolder)
                    fs::create_directories(to / relative);
                else if (!isLeftOut(path))
                    fs::copy_file(path, to / relative);
            });
        }

        Contents readContents(const fs::path& folder)
        {
            Contents result;
            visit(folder, [&](const fs::path& path, const fs::path&, const std::string& name, bool isFolder) {
                if (isFolder)
                    result.folders.insert(name);
                else
                    result.files[name] = { fs::file_size(path), hash(path) };
            });
            return result;
        }

        void writeList(const fs::path& file, const Contents& contents)
        {
            std::ofstream stream(file, std::ios::binary);
            stream << listHeader << '\n';
            for (const std::string& name : contents.folders)
                stream << "folder " << name << '\n';
            for (const auto& [name, info] : contents.files)
                stream << "file " << info.hash << ' ' << info.size << ' ' << name << '\n';
            stream << "end\n";
            stream.close();
            if (!stream)
                throw std::runtime_error("cannot write " + Files::pathToUnicodeString(file));
        }

        // None if it isn't a complete list
        std::optional<Contents> readList(const fs::path& file)
        {
            if (isLink(file))
                return std::nullopt;
            std::ifstream stream(file, std::ios::binary);
            std::string line;
            if (!std::getline(stream, line) || line != listHeader)
                return std::nullopt;
            static const std::regex filePattern(R"(file ([0-9a-f]{64}) (\d{1,18}) (.+))");
            Contents result;
            while (std::getline(stream, line))
            {
                std::smatch match;
                if (line == "end")
                    return result;
                if (line.starts_with("folder "))
                    result.folders.insert(line.substr(7));
                else if (std::regex_match(line, match, filePattern))
                    result.files[match[3]] = { std::stoull(match[2]), match[1] };
                else
                    return std::nullopt;
            }
            return std::nullopt;
        }

        // The finished backups, with the folders in which they are
        std::map<std::string, Contents> findBackups(const fs::path& home)
        {
            std::map<std::string, Contents> result;
            const fs::path folder = getBackupFolder(home);
            if (!fs::is_directory(folder))
                return result;
            for (const auto& entry : fs::directory_iterator(folder))
            {
                const std::string name = Files::pathToUnicodeString(entry.path().filename());
                if (!parseName(name) || isLink(entry.path()) || !entry.is_directory())
                    continue;
                if (auto contents = readList(entry.path() / listName))
                    result[name] = std::move(*contents);
            }
            return result;
        }

        fs::path getUnfinished(const fs::path& home, std::string_view name)
        {
            return getBackupFolder(home) / (std::string(name) + unfinishedSuffix);
        }
    }

    struct HomeLock::Impl
    {
#ifdef _WIN32
        HANDLE mFile = INVALID_HANDLE_VALUE;
#else
        int mFile = -1;
#endif
        bool mTaken = false;
    };

    HomeLock::HomeLock(const fs::path& home)
        : mImpl(std::make_unique<Impl>())
    {
        const fs::path file = home / "server.lock";
#ifdef _WIN32
        mImpl->mFile = CreateFileW(
            file.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        mImpl->mTaken = mImpl->mFile == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION;
#else
        mImpl->mFile = ::open(file.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        mImpl->mTaken = mImpl->mFile >= 0 && flock(mImpl->mFile, LOCK_EX | LOCK_NB) != 0 && errno == EWOULDBLOCK;
#endif
    }

    HomeLock::~HomeLock()
    {
#ifdef _WIN32
        if (mImpl->mFile != INVALID_HANDLE_VALUE)
            CloseHandle(mImpl->mFile);
#else
        if (mImpl->mFile >= 0)
            ::close(mImpl->mFile);
#endif
    }

    bool HomeLock::isTaken() const
    {
        return mImpl->mTaken;
    }

    fs::path getDataFolder(const fs::path& home)
    {
        return home / "data";
    }

    fs::path getBackupFolder(const fs::path& home)
    {
        return home / "backups";
    }

    std::string copyData(const fs::path& home, BackupKind kind)
    {
        const fs::path folder = getBackupFolder(home);
        fs::create_directories(folder);

        const std::string base = makeName(kind);
        std::string name = base;
        for (int i = 2; fs::exists(folder / name) || fs::exists(getUnfinished(home, name)); ++i)
            name = base + '_' + std::to_string(i);

        const fs::path unfinished = getUnfinished(home, name);
        try
        {
            copyFolder(getDataFolder(home), unfinished / "data");
        }
        catch (...)
        {
            // Made just above, under a name that didn't exist
            std::error_code ignored;
            fs::remove_all(unfinished, ignored);
            throw;
        }
        return name;
    }

    void finishBackup(const fs::path& home, std::string_view name)
    {
        if (!parseName(name))
            throw std::runtime_error("not the name of a backup");
        const fs::path unfinished = getUnfinished(home, name);
        writeList(unfinished / listName, readContents(unfinished / "data"));
        fs::rename(unfinished, getBackupFolder(home) / name);
    }

    std::vector<BackupInfo> listBackups(const fs::path& home)
    {
        std::vector<BackupInfo> result;
        for (const auto& [name, contents] : findBackups(home))
        {
            BackupInfo info{ name, *parseName(name), contents.files.size(), 0 };
            for (const auto& [path, file] : contents.files)
                info.size += file.size;
            result.push_back(std::move(info));
        }
        return result;
    }

    std::size_t pruneBackups(const fs::path& home, BackupKind kind, std::size_t kept)
    {
        const fs::path folder = getBackupFolder(home);
        std::vector<fs::path> removed;

        std::vector<fs::path> finished;
        for (const BackupInfo& info : listBackups(home))
            if (info.kind == kind)
                finished.push_back(folder / info.name);
        if (finished.size() > kept)
            removed.assign(finished.begin(), finished.end() - static_cast<std::ptrdiff_t>(kept));
        const std::size_t count = removed.size();

        if (fs::is_directory(folder))
            for (const auto& entry : fs::directory_iterator(folder))
            {
                const std::string name = Files::pathToUnicodeString(entry.path().filename());
                // Another one may be in progress
                if (name.ends_with(unfinishedSuffix)
                    && parseName(name.substr(0, name.size() - (sizeof(unfinishedSuffix) - 1))) && !isLink(entry.path())
                    && entry.is_directory()
                    && fs::file_time_type::clock::now() - entry.last_write_time() > std::chrono::hours(24))
                    removed.push_back(entry.path());
            }

        for (const fs::path& path : removed)
            fs::remove_all(path);
        return count;
    }

    std::string restoreBackup(const fs::path& home, std::string_view name)
    {
        if (!parseName(name))
            throw std::runtime_error("not the name of a backup");
        recoverData(home);

        const fs::path source = getBackupFolder(home) / name;
        const fs::path data = getDataFolder(home);
        const fs::path incoming = home / "data.restoring";
        const fs::path previous = home / "data.previous";

        // Nothing is touched until the backup is known to be complete
        const auto expected = isLink(source) ? std::nullopt : readList(source / listName);
        if (!expected)
            throw std::runtime_error("no backup of this name, or it is not complete");
        if (readContents(source / "data") != *expected)
            throw std::runtime_error("this backup is damaged: it doesn't hold what it should");

        std::string saved;
        if (fs::exists(data))
        {
            saved = copyData(home, BackupKind::Restore);
            finishBackup(home, saved);
        }

        // Left by a restore that was interrupted; what they hold is in the backups
        for (const fs::path& path : { incoming, previous })
        {
            if (isLink(path))
                throw std::runtime_error(Files::pathToUnicodeString(path) + " is a link");
            fs::remove_all(path);
        }

        copyFolder(source / "data", incoming);
        if (readContents(incoming) != *expected)
            throw std::runtime_error("the backup could not be copied (is the disk full?)");

        if (!saved.empty())
            fs::rename(data, previous);
        try
        {
            fs::rename(incoming, data);
        }
        catch (...)
        {
            recoverData(home);
            throw;
        }

        std::error_code ignored;
        fs::remove_all(previous, ignored);
        return saved;
    }

    bool recoverData(const fs::path& home)
    {
        const fs::path previous = home / "data.previous";
        if (fs::exists(getDataFolder(home)) || isLink(previous) || !fs::is_directory(previous))
            return false;
        fs::rename(previous, getDataFolder(home));
        return true;
    }
}
