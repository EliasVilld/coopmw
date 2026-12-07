#ifndef OPENMW_MWMP_GUI_SERVERSETTINGSLOCK_HPP
#define OPENMW_MWMP_GUI_SERVERSETTINGSLOCK_HPP

namespace MyGUI
{
    class Widget;
}

namespace mwmp::gui::ServerSettingsLock
{
    // Called for each widget of OpenMW's settings window: greys a [Game] setting the server enforces, with a tool tip
    // saying why, and frees it once the server no longer does
    void update(MyGUI::Widget* widget);

    // Whether the settings enforced by the server changed since the last call: the window has to be updated
    bool consumeChange();
}

#endif
