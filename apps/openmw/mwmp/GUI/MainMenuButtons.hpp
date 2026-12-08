#ifndef OPENMW_MWMP_GUI_MAINMENUBUTTONS_HPP
#define OPENMW_MWMP_GUI_MAINMENUBUTTONS_HPP

#include <functional>
#include <string>
#include <vector>

#include <MyGUI_Types.h>

#include "apps/openmw/mwbase/statemanager.hpp"

namespace MyGUI
{
    class Widget;
}

namespace mwmp::gui
{
    // The main menu as text buttons (the game's font and colours, hover and press), in place of the game's images,
    // with the multiplayer entries: Continue (the last character signed in, when there is one) and Multiplayer (My
    // characters when some are known, else the server browser). New game stays the single-player game; connected, Multiplayer takes its place.
    class MainMenuButtons
    {
    public:
        using Click = std::function<void(MyGUI::Widget*)>;

        // End of MainMenu::updateMenu: the game's image buttons of the box hidden, a text button for each id of the
        // menu's list (with ours), the box placed as the menu places its images. click: the menu's own handler
        static void replaceImages(MyGUI::Widget* box, std::vector<std::string> ids, MWBase::StateManager::State state,
            int screenWidth, int screenHeight, const Click& click);
        // Laid out again, the known characters having changed behind another window (Continue)
        static void refresh();
        // Key focus on the first text button (the menu gives it to one of its hidden images)
        static void focusFirst();
        // Our entries (continue, multiplayer): true when handled
        static bool onClick(const std::string& id);

        // Characters signed in (CharacterRegistry): one accepted, all forgotten, the newest for Continue
        static void rememberCharacter(
            const std::string& address, const std::string& name, const std::string& joined = "");
        static void forgetCharacter();
        static bool lastCharacter(std::string& address, std::string& name);

        // Test hooks: the buttons as shown, a click by id (same path as the mouse)
        static std::string describe();
        static bool click(const std::string& id);
        static bool buttonPoint(const std::string& id, MyGUI::IntPoint& point); // its centre on screen
    };
}

#endif
