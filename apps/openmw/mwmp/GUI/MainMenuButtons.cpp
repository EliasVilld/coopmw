#include "MainMenuButtons.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include <MyGUI_Button.h>
#include <MyGUI_InputManager.h>

#include <components/esm3/loadgmst.hpp>
#include <components/openmw-mp/TimedLog.hpp>

#include "apps/openmw/mwbase/environment.hpp"
#include "apps/openmw/mwbase/windowmanager.hpp"
#include "apps/openmw/mwgui/mode.hpp"
#include "apps/openmw/mwworld/esmstore.hpp"

#include "../ClientSettings.hpp"
#include "../GuiController.hpp"
#include "../Main.hpp"
#include "Widgets.hpp"

namespace mwmp::gui
{
    namespace
    {
        const char* const OURS = "Tes3mpMenuButton";
        const char* const LAST_CHARACTER_FILE = "last-character.cfg";

        std::map<std::string, Tes3mpGlowButton*> sButtons; // created once per id, kept in the menu's box
        std::vector<std::string> sShown;
        MainMenuButtons::Click sClick;

        // Caption: the game setting of the installed game when it has one, else English
        std::string caption(const std::string& id)
        {
            static const std::map<std::string, std::pair<const char*, const char*>> CAPTIONS = {
                { "return", { "sReturnToGame", "Return" } },
                { "continue", { "", "Continue" } },
                { "newgame", { "sNewGame", "New Game" } },
                { "multiplayer", { "", "Multiplayer" } },
                { "savegame", { "sSaveGame", "Save Game" } },
                { "loadgame", { "sLoadGame", "Load Game" } },
                { "options", { "", "Options" } }, // the game setting reads "Menu Options" in some languages
                { "credits", { "sCredits", "Credits" } },
                { "exitgame", { "sExitGame", "Exit" } },
            };
            const auto it = CAPTIONS.find(id);
            if (it == CAPTIONS.end())
                return id;
            if (*it->second.first != '\0')
            {
                const MWWorld::ESMStore* store = MWBase::Environment::get().getESMStore();
                const ESM::GameSetting* setting
                    = store ? store->get<ESM::GameSetting>().search(it->second.first) : nullptr;
                if (setting != nullptr && setting->mValue.getType() == ESM::VT_String
                    && !setting->mValue.getString().empty())
                    return setting->mValue.getString();
            }
            return it->second.second;
        }

        // The menu's list with our entries
        void adjust(std::vector<std::string>& ids, MWBase::StateManager::State state)
        {
            const auto newGame = std::find(ids.begin(), ids.end(), "newgame");
            if (Main::isConnected())
            {
                // no single-player game over a server: Multiplayer (the server browser) in its place
                if (newGame != ids.end())
                    *newGame = "multiplayer";
                return;
            }
            if (newGame != ids.end())
            {
                // Load Game shown with New Game, both greyed while a single-player game cannot start in this client
                if (std::find(ids.begin(), ids.end(), "loadgame") == ids.end())
                    ids.insert(newGame + 1, "loadgame");
                ids.insert(std::find(ids.begin(), ids.end(), "newgame"), "multiplayer"); // above the single-player entries
            }
            std::string address, name;
            if (state == MWBase::StateManager::State_NoGame && MainMenuButtons::lastCharacter(address, name))
                ids.insert(ids.begin(), "continue");
        }

        // A new or loaded single-player game crashes this client for now: its entries are greyed
        bool isSinglePlayerEntry(const std::string& id)
        {
            return id == "newgame" || id == "loadgame";
        }

        bool singlePlayerAvailable()
        {
            return false;
        }

        void onTextButtonClick(MyGUI::Widget* sender)
        {
            if (sClick)
                sClick(sender);
        }

        std::filesystem::path lastCharacterPath()
        {
            return ClientSettings::folder() / LAST_CHARACTER_FILE;
        }
    }

    void MainMenuButtons::replaceImages(MyGUI::Widget* box, std::vector<std::string> ids,
        MWBase::StateManager::State state, int screenWidth, int screenHeight, const Click& click)
    {
        if (box == nullptr || !Main::isInitialized())
            return;
        sClick = click;
        adjust(ids, state);

        for (size_t i = 0; i < box->getChildCount(); ++i)
        {
            MyGUI::Widget* child = box->getChildAt(i);
            child->setVisible(false); // the game's images, and our buttons shown again below
        }

        int width = 0;
        int fontHeight = 0;
        int lineHeight = 0;
        std::vector<Tes3mpGlowButton*> shown;
        for (const std::string& id : ids)
        {
            Tes3mpGlowButton*& button = sButtons[id];
            if (button == nullptr)
            {
                // its look (colours, glow, size) is in its skin
                button = box->createWidget<Tes3mpGlowButton>("Tes3mp_MenuButton", MyGUI::IntCoord(), MyGUI::Align::Default);
                button->setUserString(OURS, "1");
                button->setUserData(std::string(id)); // read by the menu's handler, as its images
                button->eventMouseButtonClick += MyGUI::newDelegate(&onTextButtonClick);
            }
            // the interface's font (font size setting) scaled up, about as large as the game's images
            fontHeight = static_cast<int>(defaultFontHeight() * button->getFontScale());
            lineHeight = static_cast<int>(fontHeight * button->getLineSpacing());
            button->setFontHeight(fontHeight);
            button->setCaption(caption(id));
            button->setEnabled(!isSinglePlayerEntry(id) || singlePlayerAvailable());
            button->setVisible(true);
            width = std::max(width, button->getTextSize().width + fontHeight);
            shown.push_back(button);
        }
        for (size_t i = 0; i < shown.size(); ++i)
            shown[i]->setCoord(0, static_cast<int>(i) * lineHeight, width, lineHeight);
        sShown.assign(ids.begin(), ids.end());

        // Placed as the menu places its images: low on the background image out of a game, else centred
        const int height = static_cast<int>(shown.size()) * lineHeight;
        if (state == MWBase::StateManager::State_NoGame)
            box->setCoord(screenWidth / 2 - width / 2, screenHeight - height - 24, width, height);
        else
            box->setCoord(screenWidth / 2 - width / 2, screenHeight / 2 - height / 2, width, height);
    }

    void MainMenuButtons::focusFirst()
    {
        for (const std::string& id : sShown)
        {
            const auto it = sButtons.find(id);
            if (it != sButtons.end() && it->second->getVisible() && it->second->getEnabled())
            {
                MWBase::Environment::get().getWindowManager()->setKeyFocusWidget(it->second);
                return;
            }
        }
    }

    bool MainMenuButtons::onClick(const std::string& id)
    {
        if (!Main::isInitialized())
            return false;
        if (id == "multiplayer")
        {
            Main::get().getGuiController()->showServerBrowser();
            return true;
        }
        if (id == "continue")
        {
            std::string address, name;
            if (lastCharacter(address, name)) // the browser, its Character window on that server
                Main::get().getGuiController()->openCharacterWindow(address, name, "");
            else
                Main::get().getGuiController()->showServerBrowser();
            return true;
        }
        return false;
    }

    void MainMenuButtons::rememberCharacter(const std::string& address, const std::string& name)
    {
        if (address.empty() || name.empty())
            return;
        std::ofstream file(lastCharacterPath(), std::ios::trunc);
        file << "address=" << address << "\nname=" << name << "\n";
        if (!file)
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Main menu: the last character could not be kept in %s",
                lastCharacterPath().string().c_str());
        else
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_VERBOSE, "Main menu: last character %s on %s kept", name.c_str(),
                address.c_str());
    }

    void MainMenuButtons::forgetCharacter()
    {
        std::error_code error;
        std::filesystem::remove(lastCharacterPath(), error);
    }

    bool MainMenuButtons::lastCharacter(std::string& address, std::string& name)
    {
        address.clear();
        name.clear();
        std::ifstream file(lastCharacterPath());
        std::string line;
        while (std::getline(file, line))
        {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (line.rfind("address=", 0) == 0)
                address = line.substr(8);
            else if (line.rfind("name=", 0) == 0)
                name = line.substr(5);
        }
        return !address.empty() && !name.empty();
    }

    std::string MainMenuButtons::describe()
    {
        std::ostringstream out;
        const bool inMenu = MWBase::Environment::get().getWindowManager()->containsMode(MWGui::GM_MainMenu);
        out << "menu visible=" << (inMenu ? 1 : 0) << " buttons=";
        bool first = true;
        for (const std::string& id : sShown)
        {
            const auto it = sButtons.find(id);
            if (it == sButtons.end() || !it->second->getVisible())
                continue;
            out << (first ? "" : ",") << id;
            first = false;
        }
        out << " captions=\"";
        first = true;
        for (const std::string& id : sShown)
        {
            const auto it = sButtons.find(id);
            if (it == sButtons.end() || !it->second->getVisible())
                continue;
            out << (first ? "" : "|") << it->second->getCaption().asUTF8();
            first = false;
        }
        out << "\" disabled=";
        first = true;
        for (const std::string& id : sShown)
        {
            const auto it = sButtons.find(id);
            if (it == sButtons.end() || !it->second->getVisible() || it->second->getEnabled())
                continue;
            out << (first ? "" : ",") << id;
            first = false;
        }
        std::string address, name;
        out << " lastcharacter=\"" << (lastCharacter(address, name) ? name + "@" + address : "") << "\"";
        return out.str();
    }

    bool MainMenuButtons::buttonPoint(const std::string& id, MyGUI::IntPoint& point)
    {
        const auto it = sButtons.find(id);
        if (it == sButtons.end() || !it->second->getVisible())
            return false;
        const MyGUI::IntCoord coord = it->second->getAbsoluteCoord();
        point = MyGUI::IntPoint(coord.left + coord.width / 2, coord.top + coord.height / 2);
        return true;
    }

    bool MainMenuButtons::click(const std::string& id)
    {
        const auto it = sButtons.find(id);
        if (it == sButtons.end() || !it->second->getVisible() || !it->second->getEnabled())
            return false;
        onTextButtonClick(it->second);
        return true;
    }
}
