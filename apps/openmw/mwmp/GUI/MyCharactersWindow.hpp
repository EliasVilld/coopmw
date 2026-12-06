#ifndef OPENMW_MWMP_GUI_MYCHARACTERSWINDOW_HPP
#define OPENMW_MWMP_GUI_MYCHARACTERSWINDOW_HPP

#include <atomic>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <MyGUI_Button.h>
#include <MyGUI_EditBox.h>
#include <MyGUI_TextBox.h>

#include "apps/openmw/mwgui/windowbase.hpp"

#include "../CharacterRegistry.hpp"

namespace mwmp::gui
{
    class Tes3mpRowList;

    // Pings of the servers of My characters, filled by a background thread
    struct CharacterServerPings
    {
        std::map<std::string, int> results; // "host:port" -> ms, -1: no answer; read once done
        std::atomic<bool> done { false };
    };

    // My characters: the characters signed in by this client (CharacterRegistry), newest first. Play signs the
    // selected one in again (at once with a kept password, else through its Character window), New character...
    // opens the Character window of its server with no name, Forget drops it, Servers... opens the server browser,
    // Back the main menu. The Ping column shows each server's answer time, or offline.
    class MyCharactersWindow : public MWGui::WindowModal
    {
    public:
        MyCharactersWindow();

        void open(); // read again from the file, the newest selected
        void close();
        bool exit() override; // Escape: Back
        void onOpen() override;
        void onFrame(float duration) override;

        // Same paths as the widgets (test hooks)
        bool select(size_t index);
        void pressPlay() { onPlayClicked(nullptr); }
        void pressNew() { onNewClicked(nullptr); }
        void pressForget() { onForgetClicked(nullptr); }
        void pressServers() { onServersClicked(nullptr); }
        void pressBack() { onBackClicked(nullptr); }
        // visible, rows as shown, selection, details, enabled buttons
        std::string describe() const;

    private:
        Tes3mpRowList* mList;
        MyGUI::TextBox* mEmptyLabel;
        MyGUI::EditBox* mStatusLabel;
        MyGUI::Button* mPlayButton;
        MyGUI::Button* mForgetButton;
        MyGUI::Button* mNewButton;
        MyGUI::Button* mServersButton;
        MyGUI::Button* mBackButton;
        std::vector<KnownCharacter> mCharacters;
        std::map<std::string, int> mPings; // "host:port" -> ms, -1: offline; absent: asking
        std::shared_ptr<CharacterServerPings> mPingQuery;

        static std::string keyOf(const KnownCharacter& character);
        const KnownCharacter* selected() const;
        void populate();
        void pingServers(); // each distinct server once, off the main thread
        void updateStatus();
        void layoutButtons();

        void onSelectionChanged(Tes3mpRowList* sender, const std::string& key);
        void onRowActivated(Tes3mpRowList* sender, const std::string& key);
        void onPlayClicked(MyGUI::Widget* sender);
        void onNewClicked(MyGUI::Widget* sender);
        void onForgetClicked(MyGUI::Widget* sender);
        void onServersClicked(MyGUI::Widget* sender);
        void onBackClicked(MyGUI::Widget* sender);
    };
}

#endif
