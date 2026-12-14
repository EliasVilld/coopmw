#include "MultiplayerSettingsTab.hpp"

#include "Localization.hpp"

#include <sstream>

#include <MyGUI_Button.h>
#include <MyGUI_EditBox.h>
#include <MyGUI_TabControl.h>
#include <MyGUI_TabItem.h>
#include <MyGUI_TextBox.h>

#include <SDL_keyboard.h>

#include <components/openmw-mp/TimedLog.hpp>

#include "apps/openmw/mwbase/environment.hpp"
#include "apps/openmw/mwbase/windowmanager.hpp"

#include "apps/openmw/mwgui/confirmationdialog.hpp"

#include "../CharacterRegistry.hpp"
#include "../ClientSettings.hpp"
#include "../GuiController.hpp"
#include "../Main.hpp"
#include "MainMenuButtons.hpp"
#include "RequiredModsDialog.hpp"
#include "Widgets.hpp"

using namespace mwmp;
using namespace mwmp::gui;

namespace
{
    constexpr int sWidth = 352;
    constexpr int sLine = 24;

    struct Tab
    {
        MyGUI::TabControl* tabs = nullptr;
        MyGUI::TabItem* item = nullptr;
        MyGUI::EditBox* master = nullptr;
        MyGUI::EditBox* port = nullptr;
        Tes3mpCheckBox* verbose = nullptr;
        Tes3mpCheckBox* greetings = nullptr;
        Tes3mpCheckBox* allyEffects = nullptr;
        MyGUI::EditBox* keySay = nullptr;
        MyGUI::EditBox* keyChatMode = nullptr;
        MyGUI::Button* forgetPasswords = nullptr;
        MyGUI::Button* forgetAll = nullptr;
        MyGUI::Button* forgetLinkSites = nullptr;
        bool changed = false;
    };

    Tab sTab;

    MyGUI::TextBox* addText(MyGUI::Widget* parent, const std::string& skin, int x, int y, int width,
        const std::string& text, MyGUI::Align align = MyGUI::Align::Left | MyGUI::Align::Top)
    {
        auto* box = parent->createWidget<MyGUI::TextBox>(skin, MyGUI::IntCoord(x, y, width, 18), align);
        box->setCaption(text);
        return box;
    }

    MyGUI::EditBox* addEdit(MyGUI::Widget* parent, int x, int y, int width, const std::string& value,
        const std::string& toolTip, MyGUI::Align align = MyGUI::Align::Left | MyGUI::Align::Top)
    {
        auto* edit = parent->createWidget<MyGUI::EditBox>("MW_TextEdit", MyGUI::IntCoord(x, y, width, sLine), align);
        edit->setCaption(value);
        edit->setEditStatic(false);
        setTextToolTip(edit, toolTip);
        return edit;
    }

    std::string text(MyGUI::EditBox* edit)
    {
        std::string value = edit->getCaption().asUTF8();
        value.erase(0, value.find_first_not_of(" \t"));
        value.erase(value.find_last_not_of(" \t") + 1);
        return value;
    }

    // Stores a value typed by the player; the file is written only when a value really changed, so that unchanged
    // defaults are never copied into the player's file
    void store(const char* category, const char* key, const std::string& value)
    {
        if (ClientSettings::getString(category, key) == value)
            return;
        ClientSettings::setString(category, key, value);
        sTab.changed = true;
    }

    // A field is committed by Enter or when it loses the focus; an invalid value is replaced by the saved one
    void commitMaster()
    {
        store("Master", "address", text(sTab.master));
    }

    void commitPort()
    {
        const std::string value = text(sTab.port);
        int port = 0;
        try
        {
            port = std::stoi(value);
        }
        catch (const std::exception&)
        {
        }
        if (port > 0 && port < 65536 && std::to_string(port) == value)
        {
            store("Master", "port", value);
        }
        else
            sTab.port->setCaption(std::to_string(ClientSettings::masterPort()));
    }

    void commitKey(MyGUI::EditBox* edit, const char* key, const char* fallback)
    {
        const std::string value = text(edit);
        if (SDL_GetScancodeFromName(value.c_str()) != SDL_SCANCODE_UNKNOWN)
        {
            store("Chat", key, value);
            if (GuiController* gui = Main::get().getGuiController())
                gui->reloadChatKeys();
        }
        else
            edit->setCaption(ClientSettings::getString("Chat", key, fallback));
    }

    void commit(MyGUI::EditBox* edit)
    {
        if (edit == sTab.master)
            commitMaster();
        else if (edit == sTab.port)
            commitPort();
        else if (edit == sTab.keySay)
            commitKey(edit, "keySay", "Y");
        else if (edit == sTab.keyChatMode)
            commitKey(edit, "keyChatMode", "F2");
    }

    void onForgetPasswordsConfirmed()
    {
        const bool done = CharacterRegistry::forgetPasswords();
        MWBase::Environment::get().getWindowManager()->messageBox(
            tr(done ? "SettingsForgetPasswordsDone" : "SettingsForgetFailed"));
    }

    void onForgetAllConfirmed()
    {
        const bool done = CharacterRegistry::forgetAll();
        MainMenuButtons::refresh();
        MWBase::Environment::get().getWindowManager()->messageBox(
            tr(done ? "SettingsForgetAllDone" : "SettingsForgetFailed"));
    }

    void onForgetLinkSitesConfirmed()
    {
        const bool done = gui::forgetLinkSites();
        MWBase::Environment::get().getWindowManager()->messageBox(
            tr(done ? "SettingsForgetLinkSitesDone" : "SettingsForgetFailed"));
    }

    void ask(const std::string& question, void (*confirmed)())
    {
        MWGui::ConfirmationDialog* dialog = MWBase::Environment::get().getWindowManager()->getConfirmationDialog();
        dialog->askForConfirmation(question);
        dialog->eventOkClicked.clear();
        dialog->eventOkClicked += MyGUI::newDelegate(confirmed);
        dialog->eventCancelClicked.clear();
    }

    // A button as wide as its text, placed at x; x moves past it
    MyGUI::Button* addButton(MyGUI::Widget* parent, int& x, int y, const std::string& caption, const std::string& toolTip)
    {
        auto* button = parent->createWidget<MyGUI::Button>(
            "MW_Button", MyGUI::IntCoord(x, y, 100, sLine), MyGUI::Align::Left | MyGUI::Align::Top);
        button->setCaption(caption);
        button->setSize(button->getTextSize().width + 24, sLine);
        setTextToolTip(button, toolTip);
        x += button->getWidth() + 8;
        return button;
    }

    struct Handlers
    {
        void onAccept(MyGUI::EditBox* edit) { commit(edit); }
        void onLostFocus(MyGUI::Widget* widget, MyGUI::Widget*) { commit(widget->castType<MyGUI::EditBox>(false)); }
        void onForgetPasswords(MyGUI::Widget*)
        {
            ask(tr("SettingsForgetPasswordsConfirm"), &onForgetPasswordsConfirmed);
        }
        void onForgetAll(MyGUI::Widget*) { ask(tr("SettingsForgetAllConfirm"), &onForgetAllConfirmed); }
        void onForgetLinkSites(MyGUI::Widget*)
        {
            ask(tr("SettingsForgetLinkSitesConfirm",
                    { { "count", static_cast<int>(gui::rememberedLinkSiteCount()) } }),
                &onForgetLinkSitesConfirmed);
        }
        void onVerbose(Tes3mpCheckBox*, bool checked)
        {
            const int before = ClientSettings::logLevel();
            ClientSettings::setVerbose(checked);
            if (ClientSettings::logLevel() != before)
                sTab.changed = true;
        }
        void onGreetings(Tes3mpCheckBox*, bool checked)
        {
            if (ClientSettings::npcGreetings() == checked)
                return;
            ClientSettings::setNpcGreetings(checked);
            sTab.changed = true;
        }
        void onAllyEffects(Tes3mpCheckBox*, bool checked)
        {
            if (ClientSettings::allyPermanentEffects() == checked)
                return;
            ClientSettings::setAllyPermanentEffects(checked);
            sTab.changed = true;
        }
    };

    Handlers sHandlers;

    void listen(MyGUI::EditBox* edit)
    {
        edit->eventEditSelectAccept += MyGUI::newDelegate(&sHandlers, &Handlers::onAccept);
        edit->eventKeyLostFocus += MyGUI::newDelegate(&sHandlers, &Handlers::onLostFocus);
    }
}

void MultiplayerSettingsTab::attach(MyGUI::TabControl* tabs)
{
    if (tabs == nullptr || sTab.item != nullptr)
        return;
    sTab.tabs = tabs;
    sTab.item = tabs->addItem(tr("SettingsTab"));
    MyGUI::Widget* page = sTab.item;
    const MyGUI::Align hstretch = MyGUI::Align::HStretch | MyGUI::Align::Top;

    int y = 4;
    addText(page, "NormalText", 4, y, sWidth, tr("SettingsMaster"));
    y += 22;
    sTab.master = addEdit(page, 4, y, sWidth - 88, ClientSettings::masterAddress(),
        tr("SettingsMasterTip"), hstretch);
    sTab.port = addEdit(page, sWidth - 78, y, 78, std::to_string(ClientSettings::masterPort()),
        tr("SettingsMasterPortTip"), MyGUI::Align::Right | MyGUI::Align::Top);
    y += sLine + 4;
    addText(page, "SandText", 4, y, sWidth, tr("SettingsMasterEmpty"), hstretch);
    y += 30;

    sTab.verbose = page->createWidget<Tes3mpCheckBox>(
        "Tes3mp_CheckBox", MyGUI::IntCoord(4, y, sWidth, 22), MyGUI::Align::Left | MyGUI::Align::Top);
    sTab.verbose->setCaption(tr("SettingsVerbose"));
    sTab.verbose->setChecked(ClientSettings::verbose());
    setTextToolTip(sTab.verbose, tr("SettingsVerboseTip"));
    y += 26;

    sTab.greetings = page->createWidget<Tes3mpCheckBox>(
        "Tes3mp_CheckBox", MyGUI::IntCoord(4, y, sWidth, 22), MyGUI::Align::Left | MyGUI::Align::Top);
    sTab.greetings->setCaption(tr("SettingsNpcGreetings"));
    sTab.greetings->setChecked(ClientSettings::npcGreetings());
    setTextToolTip(sTab.greetings, tr("SettingsNpcGreetingsTip"));
    y += 26;

    sTab.allyEffects = page->createWidget<Tes3mpCheckBox>(
        "Tes3mp_CheckBox", MyGUI::IntCoord(4, y, sWidth, 22), MyGUI::Align::Left | MyGUI::Align::Top);
    sTab.allyEffects->setCaption(tr("SettingsAllyEffects"));
    sTab.allyEffects->setChecked(ClientSettings::allyPermanentEffects());
    setTextToolTip(sTab.allyEffects, tr("SettingsAllyEffectsTip"));
    y += 34;

    addText(page, "NormalText", 4, y, sWidth, tr("SettingsChatKeys"));
    y += 22;
    addText(page, "SandText", 4, y + 3, 200, tr("SettingsKeySay"));
    sTab.keySay = addEdit(page, 210, y, 120, ClientSettings::getString("Chat", "keySay", "Y"),
        tr("SettingsKeySayTip"));
    y += sLine + 4;
    addText(page, "SandText", 4, y + 3, 200, tr("SettingsKeyChatMode"));
    sTab.keyChatMode = addEdit(page, 210, y, 120, ClientSettings::getString("Chat", "keyChatMode", "F2"),
        tr("SettingsKeyChatModeTip"));
    y += sLine + 12;

    addText(page, "SandText", 4, y, sWidth, tr("SettingsSavedIn", { { "path", ClientSettings::filePath().string() } }), hstretch);
    y += 34;

    addText(page, "NormalText", 4, y, sWidth, tr("SettingsForget"));
    y += 24;
    int x = 4;
    sTab.forgetPasswords = addButton(page, x, y, tr("SettingsForgetPasswords"), tr("SettingsForgetPasswordsTip"));
    sTab.forgetAll = addButton(page, x, y, tr("SettingsForgetAll"), tr("SettingsForgetAllTip"));
    sTab.forgetLinkSites = addButton(page, x, y, tr("SettingsForgetLinkSites"), tr("SettingsForgetLinkSitesTip"));

    listen(sTab.master);
    listen(sTab.port);
    listen(sTab.keySay);
    listen(sTab.keyChatMode);
    sTab.forgetPasswords->eventMouseButtonClick += MyGUI::newDelegate(&sHandlers, &Handlers::onForgetPasswords);
    sTab.forgetAll->eventMouseButtonClick += MyGUI::newDelegate(&sHandlers, &Handlers::onForgetAll);
    sTab.forgetLinkSites->eventMouseButtonClick += MyGUI::newDelegate(&sHandlers, &Handlers::onForgetLinkSites);
    sTab.verbose->eventCheckChanged += MyGUI::newDelegate(&sHandlers, &Handlers::onVerbose);
    sTab.greetings->eventCheckChanged += MyGUI::newDelegate(&sHandlers, &Handlers::onGreetings);
    sTab.allyEffects->eventCheckChanged += MyGUI::newDelegate(&sHandlers, &Handlers::onAllyEffects);
}

void MultiplayerSettingsTab::save()
{
    if (sTab.item == nullptr)
        return;
    // A field still being typed in counts as committed when the window closes
    commit(sTab.master);
    commit(sTab.port);
    commit(sTab.keySay);
    commit(sTab.keyChatMode);
    if (sTab.changed && ClientSettings::save())
        sTab.changed = false;
}

std::string MultiplayerSettingsTab::describe()
{
    if (sTab.item == nullptr)
        return "multiplayer tab: none";
    std::ostringstream out;
    const bool shown = MWBase::Environment::get().getWindowManager()->isSettingsWindowVisible()
        && sTab.tabs->getItemSelected() == sTab.item;
    out << "tab=" << (shown ? 1 : 0) << " master=\"" << text(sTab.master)
        << "\" port=" << text(sTab.port) << " verbose=" << (sTab.verbose->getChecked() ? 1 : 0) << " say=\""
        << text(sTab.keySay) << "\" chatmode=\"" << text(sTab.keyChatMode) << "\" saved=\""
        << ClientSettings::masterAddress() << ":" << ClientSettings::masterPort()
        << " loglevel=" << ClientSettings::logLevel() << "\" active=" << TimedLog::GetLevel() << " unsaved=" << (sTab.changed ? 1 : 0) << " file=\""
        << ClientSettings::filePath().string() << "\" greetings=" << (sTab.greetings->getChecked() ? 1 : 0)
        << " allyeffects=" << (sTab.allyEffects->getChecked() ? 1 : 0);
    return out.str();
}

bool MultiplayerSettingsTab::setField(const std::string& field, const std::string& value)
{
    if (sTab.item == nullptr)
        return false;
    if (field == "verbose")
    {
        if ((value == "1") != sTab.verbose->getChecked())
            sTab.verbose->toggle();
        return true;
    }
    if (field == "greetings")
    {
        if ((value == "1") != sTab.greetings->getChecked())
            sTab.greetings->toggle();
        return true;
    }
    if (field == "allyeffects")
    {
        if ((value == "1") != sTab.allyEffects->getChecked())
            sTab.allyEffects->toggle();
        return true;
    }
    MyGUI::EditBox* edit = field == "master" ? sTab.master
        : field == "port"                    ? sTab.port
        : field == "say"                     ? sTab.keySay
        : field == "chatmode"                ? sTab.keyChatMode
                                             : nullptr;
    if (edit == nullptr)
        return false;
    edit->setCaption(value);
    commit(edit);
    return true;
}

bool MultiplayerSettingsTab::press(const std::string& name)
{
    MyGUI::Button* button = name == "forgetpasswords" ? sTab.forgetPasswords
        : name == "forgetall"                         ? sTab.forgetAll
        : name == "forgetlinksites"                   ? sTab.forgetLinkSites
                                                      : nullptr;
    if (button == nullptr || !button->getInheritedVisible())
        return false;
    button->eventMouseButtonClick(button);
    return true;
}

bool MultiplayerSettingsTab::show()
{
    if (sTab.item == nullptr)
        return false;
    MWBase::WindowManager* windows = MWBase::Environment::get().getWindowManager();
    if (!windows->isSettingsWindowVisible())
        windows->toggleSettingsWindow();
    sTab.tabs->setItemSelected(sTab.item);
    return true;
}
