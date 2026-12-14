#include "MainMenuButtons.hpp"

#include "Localization.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>

#include <cmath>

#include <MyGUI_Button.h>
#include <MyGUI_DataStream.h>
#include <MyGUI_FactoryManager.h>
#include <MyGUI_FontManager.h>
#include <MyGUI_InputManager.h>
#include <MyGUI_ResourceManager.h>
#include <MyGUI_ResourceTrueTypeFont.h>
#include <MyGUI_XmlDocument.h>

#include <components/esm3/loadgmst.hpp>
#include <components/fallback/fallback.hpp>
#include <components/myguiplatform/myguidatamanager.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/settings/values.hpp>
#include <components/vfs/manager.hpp>
#include <components/vfs/pathutil.hpp>

#include "apps/openmw/mwbase/environment.hpp"
#include "apps/openmw/mwbase/windowmanager.hpp"
#include "apps/openmw/mwgui/confirmationdialog.hpp"
#include "apps/openmw/mwgui/mode.hpp"
#include "apps/openmw/mwworld/esmstore.hpp"

#include "../CharacterRegistry.hpp"
#include "../GuiController.hpp"
#include "../LocalSystem.hpp"
#include "../Main.hpp"
#include "Widgets.hpp"

namespace mwmp::gui
{
    namespace
    {
        const char* const OURS = "Tes3mpMenuButton";
        const char* const SHARP = "Tes3mpMenuSharpFont"; // the skin's font is the interface's: drawn sharp instead

        std::map<std::string, Tes3mpGlowButton*> sButtons; // created once per id, kept in the menu's box
        std::map<std::string, MyGUI::Widget*> sHints; // over the greyed buttons, once per id too
        std::vector<std::string> sShown;
        MainMenuButtons::Click sClick;
        std::function<void()> sLayOutAgain; // the last replaceImages

        // Caption: the game setting of the installed game when it has one, else our l10n key
        std::string caption(const std::string& id)
        {
            static const std::map<std::string, std::pair<const char*, const char*>> CAPTIONS = {
                { "return", { "sReturnToGame", "MenuReturn" } },
                { "continue", { "", "MenuContinue" } },
                { "newgame", { "sNewGame", "MenuNewGame" } },
                { "multiplayer", { "", "MenuMultiplayer" } },
                { "backtomenu", { "", "MenuBackToMenu" } },
                { "savegame", { "sSaveGame", "MenuSaveGame" } },
                { "loadgame", { "sLoadGame", "MenuLoadGame" } },
                { "options", { "", "MenuOptions" } }, // the game setting reads "Menu Options" in some languages
                { "credits", { "sCredits", "MenuCredits" } },
                { "exitgame", { "sExitGame", "MenuExit" } },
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
            return tr(it->second.second);
        }

        // The menu's list with our entries
        void adjust(std::vector<std::string>& ids, MWBase::StateManager::State state)
        {
            const auto newGame = std::find(ids.begin(), ids.end(), "newgame");
            if (Main::isConnected())
            {
                if (state == MWBase::StateManager::State_NoGame)
                {
                    // signing in: no single-player game over a server, Multiplayer (the server browser) in its place
                    if (newGame != ids.end())
                        *newGame = "multiplayer";
                    return;
                }
                // in a game: Return, Options, Back to menu (leaves the server for the main menu), Exit
                if (newGame != ids.end())
                    ids.erase(newGame);
                ids.insert(std::find(ids.begin(), ids.end(), "exitgame"), "backtomenu");
                return;
            }
            if (newGame != ids.end())
            {
                // Load Game shown with New Game, both greyed while a single-player game cannot start in this client
                if (std::find(ids.begin(), ids.end(), "loadgame") == ids.end())
                    ids.insert(newGame + 1, "loadgame");
                // below the single-player entries: New Game, Load Game, Multiplayer, Options...
                ids.insert(std::find(ids.begin(), ids.end(), "loadgame") + 1, "multiplayer");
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

        MyGUI::xml::ElementPtr setProperty(MyGUI::xml::ElementPtr resource, const std::string& key, const std::string& value)
        {
            MyGUI::xml::ElementEnumerator property = resource->getElementEnumerator();
            while (property.next("Property"))
                if (property->findAttribute("key") == key)
                {
                    property->setAttribute("value", value);
                    return property.current();
                }
            MyGUI::xml::ElementPtr added = resource->createChild("Property");
            added->addAttribute("key", key);
            added->addAttribute("value", value);
            return added;
        }

        // The game's interface font scaled up to the buttons' height blurs (a bitmap font, filtered): a TrueType font
        // drawn at that height instead, the installed game's own when it is one, else the engine's copy of the
        // game's (MysticCards). Created once per height; empty when none could be loaded (the skin's font then)
        std::string menuFont(int height)
        {
            const std::string name = "Tes3mp_MenuFont_" + std::to_string(height);
            MyGUI::ResourceManager& resources = MyGUI::ResourceManager::getInstance();
            if (resources.isExist(name))
                return name;
            static std::set<int> failed;
            if (failed.count(height))
                return std::string();

            const VFS::Manager* vfs = MWBase::Environment::get().getResourceSystem()->getVFS();
            Files::IStreamPtr stream;
            for (const std::string_view file : { Fallback::Map::getString("Fonts_Font_0"), std::string_view("MysticCards") })
            {
                const VFS::Path::Normalized path = VFS::Path::join(VFS::Path::NormalizedView("fonts"), file,
                    VFS::Path::ExtensionView("omwfont"));
                if (!file.empty() && (stream = vfs->find(path)) != nullptr)
                    break;
            }
            auto* dataManager = dynamic_cast<MyGUIPlatform::DataManager*>(&MyGUIPlatform::DataManager::getInstance());
            if (stream == nullptr || dataManager == nullptr)
            {
                failed.insert(height);
                return std::string();
            }

            MyGUI::DataStream data(stream.get());
            MyGUI::xml::Document document;
            if (!document.open(&data) || document.getRoot() == nullptr)
            {
                failed.insert(height);
                return std::string();
            }
            MyGUI::xml::ElementEnumerator resource = document.getRoot()->getElementEnumerator();
            if (!resource.next("Resource") || resource->findAttribute("type") != "ResourceTrueTypeFont")
            {
                failed.insert(height);
                return std::string();
            }
            // Size in points at 72 dpi: the height in pixels, drawn larger when the interface is scaled up
            const float scale = std::max(1.f, std::ceil(Settings::gui().mScalingFactor.get()));
            setProperty(resource.current(), "Resolution", std::to_string(static_cast<int>(72 * scale)));
            setProperty(resource.current(), "Size", std::to_string(height));

            const VFS::Path::Normalized oldPath(dataManager->getResourcePath());
            dataManager->setResourcePath(VFS::Path::NormalizedView("fonts")); // the font's Source next to it
            auto* font = static_cast<MyGUI::ResourceTrueTypeFont*>(
                MyGUI::FactoryManager::getInstance().createObject("Resource", "ResourceTrueTypeFont"));
            font->deserialization(resource.current(), MyGUI::Version(3, 2, 0));
            dataManager->setResourcePath(oldPath);
            font->setResourceName(name);
            resources.addResource(font);
            return name;
        }

        void onBackToMenuConfirmed()
        {
            MWBase::Environment::get().getWindowManager()->removeGuiMode(MWGui::GM_MainMenu);
            Main::requestReturnToBrowser(false); // from the main loop, then the main menu alone
        }

        void onTextButtonClick(MyGUI::Widget* sender)
        {
            if (sClick)
                sClick(sender);
        }

        // The button of an entry, created in the menu's box the first time
        Tes3mpGlowButton& buttonOf(MyGUI::Widget* box, const std::string& id)
        {
            Tes3mpGlowButton*& button = sButtons[id];
            if (button == nullptr)
            {
                // its look (colours, glow, size) is in its skin
                button = box->createWidget<Tes3mpGlowButton>("Tes3mp_MenuButton", MyGUI::IntCoord(), MyGUI::Align::Default);
                button->setUserString(OURS, "1");
                button->setUserData(std::string(id)); // read by the menu's handler, as its images
                button->eventMouseButtonClick += MyGUI::newDelegate(&onTextButtonClick);
                if (button->getCaptionFont() == "Default") // a skin naming another font keeps it, scaled
                    button->setUserString(SHARP, "1");
            }
            return *button;
        }

        // A disabled button gets no mouse: its tool tip is on an invisible widget over it
        void showHint(MyGUI::Widget* box, const std::string& id)
        {
            MyGUI::Widget*& hint = sHints[id];
            if (hint == nullptr)
                hint = box->createWidget<MyGUI::Widget>({}, MyGUI::IntCoord(), MyGUI::Align::Default);
            setTextToolTip(hint, tr("MenuSinglePlayerTip"));
            hint->setCoord(buttonOf(box, id).getCoord());
            hint->setVisible(true);
        }
    }

    void MainMenuButtons::replaceImages(MyGUI::Widget* box, std::vector<std::string> ids,
        MWBase::StateManager::State state, int screenWidth, int screenHeight, const Click& click)
    {
        if (box == nullptr || !Main::isInitialized())
            return;
        sClick = click;
        sLayOutAgain = [=]() { replaceImages(box, ids, state, screenWidth, screenHeight, click); };
        adjust(ids, state);

        for (size_t i = 0; i < box->getChildCount(); ++i)
        {
            MyGUI::Widget* child = box->getChildAt(i);
            child->setVisible(false); // the game's images, and our buttons shown again below
        }

        // the arrows and Tab follow the order of creation: all created at once, in an order every menu keeps
        for (const char* id : { "return", "continue", "newgame", "savegame", "loadgame", "multiplayer", "options",
                 "backtomenu", "credits", "exitgame" })
            buttonOf(box, id).setVisible(false);

        int width = 0;
        int fontHeight = 0;
        int lineHeight = 0;
        std::vector<Tes3mpGlowButton*> shown;
        for (const std::string& id : ids)
        {
            Tes3mpGlowButton* button = &buttonOf(box, id);
            // the interface's font (font size setting) scaled up, about as large as the game's images
            fontHeight = static_cast<int>(defaultFontHeight() * button->getFontScale());
            lineHeight = static_cast<int>(fontHeight * button->getLineSpacing());
            int textHeight = fontHeight;
            if (button->getUserString(SHARP) == "1")
            {
                // drawn at its own height, not scaled (unless the interface itself is scaled up)
                const std::string font = menuFont(fontHeight);
                button->setCaptionFont(font.empty() ? "Default" : font);
                const MyGUI::IFont* loaded = font.empty() ? nullptr : MyGUI::FontManager::getInstance().getByName(font);
                if (loaded != nullptr && Settings::gui().mScalingFactor.get() <= 1.f)
                    textHeight = loaded->getDefaultHeight();
            }
            button->setFontHeight(textHeight);
            button->setCaption(caption(id));
            button->setEnabled(!isSinglePlayerEntry(id) || singlePlayerAvailable());
            button->setVisible(true);
            width = std::max(width, button->getTextSize().width + fontHeight);
            shown.push_back(button);
        }
        for (size_t i = 0; i < shown.size(); ++i)
            shown[i]->setCoord(0, static_cast<int>(i) * lineHeight, width, lineHeight);
        for (const std::string& id : ids)
            if (!buttonOf(box, id).getEnabled())
                showHint(box, id);
        sShown.assign(ids.begin(), ids.end());

        // Out of a game, low on the background image (104 px above its bottom, clear of the version text), else
        // centred
        const int height = static_cast<int>(shown.size()) * lineHeight;
        if (state == MWBase::StateManager::State_NoGame)
            box->setCoord(screenWidth / 2 - width / 2, screenHeight - height - 104, width, height);
        else
            box->setCoord(screenWidth / 2 - width / 2, screenHeight / 2 - height / 2, width, height);
    }

    void MainMenuButtons::refresh()
    {
        const std::function<void()> layOut = sLayOutAgain; // a copy: replaced while it runs
        if (layOut)
            layOut();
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
            // out of a game, the characters already signed in first; connected, or none yet, the server browser
            if (!Main::isConnected() && !CharacterRegistry::list().empty())
                Main::get().getGuiController()->showMyCharacters();
            else
                Main::get().getGuiController()->showServerBrowser();
            return true;
        }
        if (id == "backtomenu")
        {
            // asked first, as Exit in a game
            MWGui::ConfirmationDialog* dialog = MWBase::Environment::get().getWindowManager()->getConfirmationDialog();
            dialog->askForConfirmation(tr("MenuBackToMenuConfirm"));
            dialog->eventOkClicked.clear();
            dialog->eventOkClicked += MyGUI::newDelegate(&onBackToMenuConfirmed);
            dialog->eventCancelClicked.clear();
            return true;
        }
        if (id == "continue")
        {
            std::string address, name;
            if (lastCharacter(address, name)) // at once with its kept password, else its Character window
                Main::get().getGuiController()->playCharacter(address, name);
            else
                Main::get().getGuiController()->showServerBrowser();
            return true;
        }
        return false;
    }

    void MainMenuButtons::rememberCharacter(
        const std::string& address, const std::string& name, const std::string& joined)
    {
        // the hash of this sign-in, kept protected only if the Character window asked for it
        CharacterRegistry::signedIn(address, name, Main::get().getLocalSystem()->getPasswordHash(), joined);
    }

    void MainMenuButtons::forgetCharacter()
    {
        CharacterRegistry::forgetAll();
    }

    bool MainMenuButtons::lastCharacter(std::string& address, std::string& name)
    {
        KnownCharacter character;
        const bool known = CharacterRegistry::last(character);
        address = character.address;
        name = character.account;
        return known;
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
        out << " lit=";
        first = true;
        for (const std::string& id : sShown)
        {
            const auto it = sButtons.find(id);
            if (it == sButtons.end() || !it->second->getVisible() || !it->second->isLit())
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
