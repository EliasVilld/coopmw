#include "MultiplayerSettingsTab.hpp"

#include <sstream>

#include <MyGUI_EditBox.h>
#include <MyGUI_TabControl.h>
#include <MyGUI_TabItem.h>
#include <MyGUI_TextBox.h>

#include <SDL_keyboard.h>

#include <components/openmw-mp/TimedLog.hpp>

#include "apps/openmw/mwbase/environment.hpp"
#include "apps/openmw/mwbase/windowmanager.hpp"

#include "../ClientSettings.hpp"
#include "../GuiController.hpp"
#include "../Main.hpp"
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
        MyGUI::EditBox* keySay = nullptr;
        MyGUI::EditBox* keyChatMode = nullptr;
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

    struct Handlers
    {
        void onAccept(MyGUI::EditBox* edit) { commit(edit); }
        void onLostFocus(MyGUI::Widget* widget, MyGUI::Widget*) { commit(widget->castType<MyGUI::EditBox>(false)); }
        void onVerbose(Tes3mpCheckBox*, bool checked)
        {
            const int before = ClientSettings::logLevel();
            ClientSettings::setVerbose(checked);
            if (ClientSettings::logLevel() != before)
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
    sTab.item = tabs->addItem(" Multiplayer ");
    MyGUI::Widget* page = sTab.item;
    const MyGUI::Align hstretch = MyGUI::Align::HStretch | MyGUI::Align::Top;

    int y = 4;
    addText(page, "NormalText", 4, y, sWidth, "Master server (address and port)");
    y += 22;
    sTab.master = addEdit(page, 4, y, sWidth - 88, ClientSettings::masterAddress(),
        "Server that lists the Internet servers in the server browser. Empty: no master server query.", hstretch);
    sTab.port = addEdit(page, sWidth - 78, y, 78, std::to_string(ClientSettings::masterPort()),
        "Port of the master server", MyGUI::Align::Right | MyGUI::Align::Top);
    y += sLine + 4;
    addText(page, "SandText", 4, y, sWidth, "Empty address: no master server query.", hstretch);
    y += 30;

    sTab.verbose = page->createWidget<Tes3mpCheckBox>(
        "Tes3mp_CheckBox", MyGUI::IntCoord(4, y, sWidth, 22), MyGUI::Align::Left | MyGUI::Align::Top);
    sTab.verbose->setCaption("Verbose log (diagnostic traces)");
    sTab.verbose->setChecked(ClientSettings::verbose());
    setTextToolTip(sTab.verbose, "Writes the diagnostic traces of multiplayer to the log. Off: a sober log.");
    y += 34;

    addText(page, "NormalText", 4, y, sWidth, "Chat keys");
    y += 22;
    addText(page, "SandText", 4, y + 3, 200, "Type a message");
    sTab.keySay = addEdit(page, 210, y, 120, ClientSettings::getString("Chat", "keySay", "Y"),
        "Key name, for example Y, T or F3");
    y += sLine + 4;
    addText(page, "SandText", 4, y + 3, 200, "Show or hide the chat");
    sTab.keyChatMode = addEdit(page, 210, y, 120, ClientSettings::getString("Chat", "keyChatMode", "F2"),
        "Key name, for example F2");
    y += sLine + 12;

    addText(page, "SandText", 4, y, sWidth, "Saved in " + ClientSettings::filePath().string(), hstretch);

    listen(sTab.master);
    listen(sTab.port);
    listen(sTab.keySay);
    listen(sTab.keyChatMode);
    sTab.verbose->eventCheckChanged += MyGUI::newDelegate(&sHandlers, &Handlers::onVerbose);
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
        << ClientSettings::filePath().string() << "\"";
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
