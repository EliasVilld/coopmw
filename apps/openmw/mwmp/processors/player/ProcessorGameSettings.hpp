#ifndef OPENMW_PROCESSORGAMESETTINGS_HPP
#define OPENMW_PROCESSORGAMESETTINGS_HPP

#include "apps/openmw/mwbase/environment.hpp"
#include "apps/openmw/mwworld/worldimp.hpp"
#include "apps/openmw/mwgui/windowmanagerimp.hpp"

#include "../PlayerProcessor.hpp"
#include "../Main.hpp"
#include "../Networking.hpp"
#include "../MechanicsHelper.hpp"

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
            static const int initialLogLevel = TimedLog::GetLevel();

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
                    TimedLog::SetLevel(player->enforcedLogLevel);
                }
                else if (initialLogLevel != TimedLog::GetLevel())
                {
                    LOG_APPEND(TimedLog::LOG_INFO, "- log level has been reset to initial value %i", initialLogLevel);
                    TimedLog::SetLevel(initialLogLevel);
                }

                MWBase::Environment::get().getWorld()->setPhysicsFramerate(player->physicsFramerate);

                // coop 0.52 : mods Lua purement client, autorises si le serveur n'envoie pas ce reglage. Cle propre a
                // la coop : jamais recopiee dans les reglages d'OpenMW (elle finirait dans settings.cfg)
                bool clientOnlyModsAllowed = true;
                // P70: a setting the server no longer enforces goes back to the player's value
                MechanicsHelper::restorePlayerGameSettings();
                for (auto setting : player->gameSettings)
                {
                    if (setting.first == Networking::CLIENT_ONLY_MODS_SETTING)
                        clientOnlyModsAllowed = setting.second != "false" && setting.second != "0";
                    if (MechanicsHelper::isCoopSetting(setting.first))
                        continue; // lu dans player->gameSettings au besoin (MechanicsHelper::getCoopSetting)
                    MechanicsHelper::applyServerGameSetting(setting.first, setting.second);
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
