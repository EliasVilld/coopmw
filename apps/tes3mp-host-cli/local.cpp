#include "local.hpp"

#include <components/files/configurationmanager.hpp>
#include <components/files/conversion.hpp>
#include <components/settings/parser.hpp>

#include <chrono>
#include <deque>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <regex>
#include <stdexcept>

namespace host
{
    namespace
    {
        namespace control = mwmp::control;
        namespace fs = std::filesystem;

        // By name, so by date
        std::map<std::string, fs::path> findLogs(const fs::path& folder)
        {
            static const std::regex pattern(R"(tes3mp-server-\d{4}-\d{2}-\d{2}-\d{2}_\d{2}_\d{2}\.log)");
            std::map<std::string, fs::path> result;
            if (fs::is_directory(folder))
                for (const auto& entry : fs::directory_iterator(folder))
                {
                    const std::string name = Files::pathToUnicodeString(entry.path().filename());
                    if (std::regex_match(name, pattern) && fs::is_regular_file(entry.symlink_status()))
                        result[name] = entry.path();
                }
            return result;
        }

        void checkStopped(const control::HomeLock& lock)
        {
            if (lock.isTaken())
                throw std::runtime_error("the server is running: stop it first");
        }
    }

    fs::path findHome(const Files::ConfigurationManager& configuration)
    {
        Settings::CategorySettingValueMap settings;
        Settings::SettingsFileParser parser;
        for (const fs::path& folder : { configuration.getLocalPath(), configuration.getGlobalPath() })
        {
            const fs::path file = folder / "tes3mp-server-default.cfg";
            if (!fs::exists(file))
                continue;
            parser.loadSettingsFile(file, settings);
            break;
        }
        const fs::path file = configuration.getUserConfigPath() / "tes3mp-server.cfg";
        if (fs::exists(file))
            parser.loadSettingsFile(file, settings, false, true);

        const auto home = settings.find({ "Plugins", "home" });
        if (home == settings.end())
            throw std::runtime_error("the settings of the server are not found: run this from the folder of the server");
        const fs::path path = fs::absolute(Files::pathFromUnicodeString(home->second));
        if (!fs::is_directory(path))
            throw std::runtime_error("the folder of the server is not found: " + Files::pathToUnicodeString(path));
        return path;
    }

    std::string backUpStopped(const fs::path& home, control::BackupKind kind)
    {
        const control::HomeLock lock(home);
        checkStopped(lock);
        const std::string name = control::copyData(home, kind);
        control::finishBackup(home, name);
        return name;
    }

    std::string restoreStopped(const fs::path& home, const std::string& backup)
    {
        const control::HomeLock lock(home);
        checkStopped(lock);
        return control::restoreBackup(home, backup);
    }

    bool printLog(const fs::path& folder, std::size_t lines)
    {
        const auto logs = findLogs(folder);
        if (logs.empty())
        {
            std::cerr << "No log." << std::endl;
            return false;
        }
        std::ifstream stream(logs.rbegin()->second);
        std::deque<std::string> last;
        std::string line;
        while (std::getline(stream, line))
        {
            // Nothing that could control the terminal
            for (char& c : line)
                if ((static_cast<unsigned char>(c) < 0x20 && c != '\t') || c == 0x7F)
                    c = ' ';
            last.push_back(line);
            if (last.size() > lines)
                last.pop_front();
        }
        for (const std::string& text : last)
            std::cout << text << '\n';
        return true;
    }

    std::size_t purgeLogs(const fs::path& folder, std::size_t days)
    {
        auto logs = findLogs(folder);
        if (!logs.empty())
            logs.erase(std::prev(logs.end()));
        const auto limit = fs::file_time_type::clock::now() - std::chrono::hours(24) * days;
        std::size_t count = 0;
        for (const auto& [name, path] : logs)
            if (fs::last_write_time(path) < limit && fs::remove(path))
                ++count;
        return count;
    }
}
