#include "local.hpp"

#include <components/files/configurationmanager.hpp>
#include <components/files/conversion.hpp>
#include <components/settings/parser.hpp>

#include <stdexcept>

namespace host
{
    namespace
    {
        namespace control = mwmp::control;
        namespace fs = std::filesystem;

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
}
