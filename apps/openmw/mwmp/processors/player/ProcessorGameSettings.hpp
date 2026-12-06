#ifndef OPENMW_PROCESSORGAMESETTINGS_HPP
#define OPENMW_PROCESSORGAMESETTINGS_HPP

#include "apps/openmw/mwbase/environment.hpp"
#include "apps/openmw/mwworld/worldimp.hpp"
#include "apps/openmw/mwgui/windowmanagerimp.hpp"

#include "../PlayerProcessor.hpp"
#include "../../Main.hpp"
#include "../../Networking.hpp"
#include "../../GameSettingsSync.hpp"
#include "../../LuaHooks.hpp"
#include "../../ClientSettings.hpp"

namespace mwmp
{
    class ProcessorGameSettings final: public PlayerProcessor
    {
        const std::string GAME_SETTING_CATEGORY = "Game";
        const std::string VR_SETTING_CATEGORY = "VR";
    public:
        ProcessorGameSettings()
        {
            BPP_INIT(ID_GAME_SETTINGS)
        }

        void Do(PlayerPacket &packet, BasePlayer *player) override
        {
            if (isLocal())
            {
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Received ID_GAME_SETTINGS");
                LOG_APPEND(TimedLog::LOG_INFO, "- player %s rest in beds, %s rest in the wilderness, %s wait",
                    player->bedRestAllowed ? "can" : "cannot", player->wildernessRestAllowed ? "can" : "cannot",
                    player->waitAllowed ? "can" : "cannot");

                if (MWBase::Environment::get().getWindowManager()->isGuiMode())
                {
                    if (MWBase::Environment::get().getWindowManager()->isConsoleMode() && !player->consoleAllowed)
                        MWBase::Environment::get().getWindowManager()->popGuiMode();
                    else if (MWBase::Environment::get().getWindowManager()->getMode() == MWGui::GM_Rest &&
                        (!player->bedRestAllowed || !player->wildernessRestAllowed || !player->waitAllowed))
                        MWBase::Environment::get().getWindowManager()->popGuiMode();
                }

                if (player->enforcedLogLevel > -1)
                {
                    LOG_APPEND(TimedLog::LOG_INFO, "- server is enforcing log level %i", player->enforcedLogLevel);
                    ClientSettings::applyLogLevel(player->enforcedLogLevel);
                }
                else if (ClientSettings::logLevel() != TimedLog::GetLevel())
                {
                    // Not enforced: the player's level (multiplayer settings), which may have changed since
                    LOG_APPEND(TimedLog::LOG_INFO, "- log level has been reset to the player's value %i",
                        ClientSettings::logLevel());
                    ClientSettings::applyLogLevel();
                }

                MWBase::Environment::get().getWorld()->setPhysicsFramerate(player->physicsFramerate);

                // Client-only Lua mods, allowed when the server does not send this setting. A key of the multiplayer
                // client only: never copied into OpenMW's settings (it would end up in settings.cfg)
                bool clientOnlyModsAllowed = true;
                // A setting the server no longer enforces goes back to the player's value
                GameSettingsSync::restorePlayerGameSettings();
                // Rules per category of action, applied by the client to the writes of identified Lua mods
                LuaHooks::setActionRules(player->gameSettings);
                for (auto setting : player->gameSettings)
                {
                    if (setting.first == Networking::CLIENT_ONLY_MODS_SETTING)
                        clientOnlyModsAllowed = setting.second != "false" && setting.second != "0";
                    if (GameSettingsSync::isCoopSetting(setting.first))
                        continue; // read from player->gameSettings when needed (GameSettingsSync::getCoopSetting)
                    GameSettingsSync::applyServerGameSetting(setting.first, setting.second);
                }
                Main::get().getNetworking()->applyClientOnlyModsPolicy(clientOnlyModsAllowed);

                // Only read VR settings for players using a VR build
#ifdef USE_OPENXR
                for (auto setting : player->vrSettings)
                {
                    Settings::Manager::setString(setting.first, VR_SETTING_CATEGORY, setting.second);
                }
#endif
            }
        }
    };
}

#endif //OPENMW_PROCESSORGAMESETTINGS_HPP
