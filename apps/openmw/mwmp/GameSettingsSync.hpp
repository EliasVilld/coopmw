#ifndef OPENMW_MWMP_GAMESETTINGSSYNC_HPP
#define OPENMW_MWMP_GAMESETTINGSSYNC_HPP

#include <string>
#include <string_view>

namespace mwmp
{
    // Settings sent by the server (ID_GAME_SETTINGS): config.gameSettings, and those that LoadSettings adds
    namespace GameSettingsSync
    {
        // Coop settings, never copied into the player's OpenMW settings
        inline constexpr const char* SETTING_ALLOW_PVP = "allow pvp";
        inline constexpr const char* SETTING_ALLOW_PVP_IN_TEAM = "allow pvp in team";
        inline constexpr const char* SETTING_SHARE_ENEMY_HEALTH = "share enemy health";
        inline constexpr const char* SETTING_SHOW_ALLY_STATUS = "show ally status";
        inline constexpr const char* SETTING_SHARED_GLOBALS = "shared globals";
        bool isCoopSetting(const std::string& name);
        // Boolean value of a coop setting ("false"/"0" = false), or defaultValue if the server does not send it
        bool getCoopSetting(const std::string& name, bool defaultValue);
        // Whether every player has the same value of this script global (list sent by the server, in lower case)
        bool isSharedGlobal(std::string_view name);
        // OpenMW [Game] setting enforced by the server (config.gameSettings). In 0.52 the engine reads typed values
        // cached at startup (Settings::game()): writing the string alone would have no effect.
        // Only the cached value changes, the player's settings.cfg keeps their own values
        void applyServerGameSetting(const std::string& name, const std::string& value);
        // Gives the player back their own values for the settings enforced by the server (new settings packet,
        // connection to another server, disconnection)
        void restorePlayerGameSettings();
        // Whether the current server enforces this [Game] setting
        bool isEnforced(const std::string& name);
        // Whether the enforced settings changed since the last call
        bool consumeChange();
    }
}

#endif // OPENMW_MWMP_GAMESETTINGSSYNC_HPP
