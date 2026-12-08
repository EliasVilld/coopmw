#include <optional>
#include <set>
#include <stdexcept>
#include <utility>

#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/Utils.hpp>
#include <components/settings/settings.hpp>
#include <components/settings/values.hpp>

#include "GameSettingsSync.hpp"
#include "LocalPlayer.hpp"
#include "LuaHooks.hpp"
#include "Main.hpp"
#include "Networking.hpp"

using namespace mwmp;

bool mwmp::GameSettingsSync::isCoopSetting(const std::string& name)
{
    return name == SETTING_ALLOW_PVP || name == SETTING_ALLOW_PVP_IN_TEAM || name == SETTING_SHARE_ENEMY_HEALTH
        || name == SETTING_SHOW_ALLY_STATUS
        || name == SETTING_SHARED_GLOBALS
        || name == mwmp::Networking::CLIENT_ONLY_MODS_SETTING || name.starts_with(LuaHooks::ACTION_RULE_PREFIX);
}

bool mwmp::GameSettingsSync::getCoopSetting(const std::string& name, bool defaultValue)
{
    const auto& settings = mwmp::Main::get().getLocalPlayer()->gameSettings;
    const auto it = settings.find(name);
    if (it == settings.end())
        return defaultValue;
    return it->second != "false" && it->second != "0";
}

bool mwmp::GameSettingsSync::isSharedGlobal(std::string_view name)
{
    const auto& settings = mwmp::Main::get().getLocalPlayer()->gameSettings;
    const auto it = settings.find(SETTING_SHARED_GLOBALS);
    return it != settings.end()
        && ("," + it->second + ",").find("," + Misc::StringUtils::lowerCase(name) + ",") != std::string::npos;
}

namespace
{
    // Updates the cached typed value if the setting exists with this type (Settings::find throws for another type
    // and returns nullptr for an unknown setting)
    template <class T>
    bool setCachedSetting(std::string_view category, std::string_view name)
    {
        try
        {
            Settings::SettingValue<T>* setting = Settings::find<T>(category, name);
            if (setting == nullptr)
                return false;
            setting->set(Settings::Manager::get<T>(name, category));
            return true;
        }
        catch (const std::invalid_argument&)
        {
            return false;
        }
    }

    constexpr std::string_view sGameCategory = "Game";

    // Gives the cached value read by the engine the wanted value without touching the player's settings
    // (settings.cfg): their entry is put back as it was (or removed if they had none). False if the setting is
    // unknown or of an unhandled type (bool, int, float). Depends on Settings::Manager internals (mUserSettings):
    // to review at the next change of OpenMW settings
    bool setCachedOnly(const std::string& name, const std::string& value)
    {
        auto& userSettings = Settings::Manager::mUserSettings;
        const Settings::CategorySetting key(std::string(sGameCategory), name);
        const auto found = userSettings.find(key);
        const std::optional<std::string> playerValue
            = found != userSettings.end() ? std::optional<std::string>(found->second) : std::nullopt;

        bool applied = false;
        try
        {
            Settings::Manager::setString(name, sGameCategory, value);
            applied = setCachedSetting<bool>(sGameCategory, name) || setCachedSetting<int>(sGameCategory, name)
                || setCachedSetting<float>(sGameCategory, name);
        }
        catch (...)
        {
            if (playerValue)
                userSettings[key] = *playerValue;
            else
                userSettings.erase(key);
            Settings::Manager::resetPendingChanges({ key });
            throw;
        }
        if (playerValue)
            userSettings[key] = *playerValue;
        else
            userSettings.erase(key);
        Settings::Manager::resetPendingChanges({ key });
        return applied;
    }

    // Settings enforced by the current server, to give back to the player when changing or leaving servers
    std::set<std::string> sServerGameSettings;
    bool sChanged = false;
}

void mwmp::GameSettingsSync::applyServerGameSetting(const std::string& name, const std::string& value)
{
    try
    {
        if (setCachedOnly(name, value))
        {
            sServerGameSettings.insert(name);
            sChanged = true;
            LOG_APPEND(TimedLog::LOG_INFO, "- game setting \"%s\" applied for this server: %s", name.c_str(),
                value.c_str());
        }
        else
            LOG_APPEND(TimedLog::LOG_WARN, "- game setting \"%s\" is unknown or not of a simple type, ignored",
                name.c_str());
    }
    catch (const std::exception& e)
    {
        LOG_APPEND(TimedLog::LOG_WARN, "- game setting \"%s\" = \"%s\" rejected: %s", name.c_str(), value.c_str(),
            e.what());
    }
}

void mwmp::GameSettingsSync::restorePlayerGameSettings()
{
    for (const std::string& name : sServerGameSettings)
    {
        try
        {
            // Player's value: their own in settings.cfg, otherwise the default value
            setCachedOnly(name, Settings::Manager::getString(name, sGameCategory));
        }
        catch (const std::exception& e)
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Game setting \"%s\" could not be restored: %s", name.c_str(),
                e.what());
        }
    }
    if (sServerGameSettings.empty())
        return;
    sChanged = true;
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Restored the player's own value of %zu game setting(s)",
        sServerGameSettings.size());
    sServerGameSettings.clear();
}

bool mwmp::GameSettingsSync::isEnforced(const std::string& name)
{
    return sServerGameSettings.contains(name);
}

bool mwmp::GameSettingsSync::consumeChange()
{
    return std::exchange(sChanged, false);
}
