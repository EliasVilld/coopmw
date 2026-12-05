#ifndef OPENMW_MWMP_MULTIPLAYERSETTINGSTAB_HPP
#define OPENMW_MWMP_MULTIPLAYERSETTINGSTAB_HPP

#include <string>

namespace MyGUI
{
    class TabControl;
}

namespace mwmp::gui
{
    /*
        tes3mp addition (coop 0.52): "Multiplayer" tab of OpenMW's settings window. It shows the settings of the
        multiplayer client (ClientSettings, tes3mp-client.cfg, never OpenMW's settings.cfg): master server of the
        server browser (empty address: no master query), verbose log, chat keys.

        Built in code on the window's tab control by attach (one hook in SettingsWindow's constructor); the values
        are written to the file by save (one hook when the window closes).
    */
    class MultiplayerSettingsTab
    {
    public:
        static void attach(MyGUI::TabControl* tabs);
        static void save();

        // State as shown, on one line (diagnostics and automated tests)
        static std::string describe();
        // Types a value in a field and commits it as the player does (Enter): master, port, verbose (0|1), say,
        // chatmode; false when the field is unknown
        static bool setField(const std::string& field, const std::string& value);
        // Shows the settings window on this tab
        static bool show();
    };
}

#endif
