#include "ClientSettings.hpp"

#include <algorithm>

#include <components/files/fixedpath.hpp>
#include <components/openmw-mp/ConfigFolder.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/settings/categories.hpp>
#include <components/settings/parser.hpp>

#include "ClientExtension.hpp"
#include "StackTrace.hpp"

using namespace mwmp;

namespace
{
    Settings::CategorySettingValueMap sDefaults;
    Settings::CategorySettingValueMap sUser;
    std::filesystem::path sFilePath;

    constexpr std::string_view sFileName = "tes3mp-client.cfg";

    std::filesystem::path configFolder(const std::filesystem::path& userConfigPath)
    {
        return chooseConfigFolder(userConfigPath, Files::FixedPath<>(sOpenMWFolderName).getUserConfigPath(),
            Files::FixedPath<>(sOwnFolderName).getUserConfigPath());
    }

    void loadFile(const std::filesystem::path& file, Settings::CategorySettingValueMap& map)
    {
        if (!std::filesystem::exists(file))
            return;
        try
        {
            Settings::SettingsFileParser parser;
            parser.loadSettingsFile(file, map, false, true);
        }
        catch (const std::exception& e)
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "Cannot read %s: %s", file.string().c_str(), e.what());
        }
    }

    const std::string* find(std::string_view category, std::string_view key)
    {
        const Settings::CategorySetting setting{ std::string(category), std::string(key) };
        auto it = sUser.find(setting);
        if (it != sUser.end())
            return &it->second;
        it = sDefaults.find(setting);
        return it != sDefaults.end() ? &it->second : nullptr;
    }
}

void ClientSettings::load(const std::filesystem::path& userConfigPath, const std::filesystem::path& defaultsFile)
{
    sDefaults.clear();
    sUser.clear();
    loadFile(defaultsFile, sDefaults);
    sFilePath = configFolder(userConfigPath) / sFileName;
    loadFile(sFilePath, sUser);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Multiplayer settings: %s", sFilePath.string().c_str());
}

bool ClientSettings::save()
{
    try
    {
        std::filesystem::create_directories(sFilePath.parent_path());
        Settings::SettingsFileParser parser;
        parser.saveSettingsFile(sFilePath, sUser);
        return true;
    }
    catch (const std::exception& e)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "Cannot write %s: %s", sFilePath.string().c_str(), e.what());
        return false;
    }
}

const std::filesystem::path& ClientSettings::filePath()
{
    return sFilePath;
}

std::filesystem::path ClientSettings::folder()
{
    return sFilePath.parent_path();
}

std::string ClientSettings::getString(std::string_view category, std::string_view key, std::string_view fallback)
{
    const std::string* value = find(category, key);
    return value ? *value : std::string(fallback);
}

int ClientSettings::getInt(std::string_view category, std::string_view key, int fallback)
{
    const std::string* value = find(category, key);
    if (!value)
        return fallback;
    try
    {
        return std::stoi(*value);
    }
    catch (const std::exception&)
    {
        return fallback;
    }
}

float ClientSettings::getFloat(std::string_view category, std::string_view key, float fallback)
{
    const std::string* value = find(category, key);
    if (!value)
        return fallback;
    try
    {
        return std::stof(*value);
    }
    catch (const std::exception&)
    {
        return fallback;
    }
}

void ClientSettings::setString(std::string_view category, std::string_view key, const std::string& value)
{
    sUser[Settings::CategorySetting{ std::string(category), std::string(key) }] = value;
}

std::string ClientSettings::masterAddress()
{
    std::string address = getString("Master", "address");
    address.erase(0, address.find_first_not_of(" \t"));
    address.erase(address.find_last_not_of(" \t") + 1);
    return address;
}

unsigned short ClientSettings::masterPort()
{
    const int port = getInt("Master", "port", 25561);
    return (port > 0 && port < 65536) ? static_cast<unsigned short>(port) : 25561;
}

int ClientSettings::logLevel()
{
    return std::clamp(getInt("General", "logLevel", TimedLog::LOG_VERBOSE), static_cast<int>(TimedLog::LOG_VERBOSE),
        static_cast<int>(TimedLog::LOG_FATAL));
}

bool ClientSettings::verbose()
{
    return logLevel() == TimedLog::LOG_VERBOSE;
}

void ClientSettings::setVerbose(bool verbose)
{
    // Unticking keeps a stricter level chosen in the file (warnings or errors only)
    if (verbose)
        setString("General", "logLevel", std::to_string(TimedLog::LOG_VERBOSE));
    else if (logLevel() == TimedLog::LOG_VERBOSE)
        setString("General", "logLevel", std::to_string(TimedLog::LOG_INFO));
    applyLogLevel();
}

bool ClientSettings::npcGreetings()
{
    return getString("Gameplay", "npcGreetings", "true") != "false";
}

void ClientSettings::setNpcGreetings(bool enabled)
{
    setString("Gameplay", "npcGreetings", enabled ? "true" : "false");
}

bool ClientSettings::allyPermanentEffects()
{
    return getString("Gameplay", "allyPermanentEffects", "false") == "true";
}

void ClientSettings::setAllyPermanentEffects(bool enabled)
{
    setString("Gameplay", "allyPermanentEffects", enabled ? "true" : "false");
}

void ClientSettings::applyLogLevel()
{
    applyLogLevel(logLevel());
}

void ClientSettings::applyLogLevel(int level)
{
    TimedLog::SetLevel(level);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Log level: %d (0 - verbose, 1 - info)", level);
    // Diagnostic traces are written when their level passes the log level: always under a client extension that
    // asks for them, otherwise in verbose mode only
    setRefIdStackTraces(ClientExtension::traceLevel() >= level);
}
