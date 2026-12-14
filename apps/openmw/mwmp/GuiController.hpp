#ifndef OPENMW_MWMP_GUICONTROLLER_HPP
#define OPENMW_MWMP_GUICONTROLLER_HPP

#include <MyGUI_KeyCode.h>

#include <components/settings/settings.hpp>

#include "apps/openmw/mwgui/mode.hpp"

#include <components/openmw-mp/Base/BasePlayer.hpp>
#include "GUI/PlayerMarkerCollection.hpp"
#include "GUI/PromptDialog.hpp"
#include "GUI/ServerBrowserWindow.hpp"
#include "ContentAdjust.hpp"

namespace MWGui
{
    class LocalMapBase;
    class MapWindow;
}

namespace mwmp
{
    namespace gui
    {
        class ListDialog;
        class ChatWindow;
        class MyCharactersWindow;
    }
    class GuiController
    {
    public:
        enum GM
        {
            GM_VR_MetaMenu = MWGui::GM_QuickKeysMenu + 1, // Put this dummy GuiMode here because it's used in VR
            GM_TES3MP_InputBox,
            GM_TES3MP_ListBox,
            GM_TES3MP_ServerBrowser
        };
        GuiController();
        ~GuiController();
        void cleanUp();

        void refreshGuiMode(MWGui::GuiMode guiMode);

        void setupChat();
        // Chat keys read again from the multiplayer settings (Multiplayer tab of the settings window)
        void reloadChatKeys();

        void printChatMessage(std::string &msg);
        void setChatVisible(bool chatVisible);

        void showMessageBox(const BasePlayer::GUIMessageBox &guiMessageBox);
        void showCustomMessageBox(const BasePlayer::GUIMessageBox &guiMessageBox);
        void showInputBox(const BasePlayer::GUIMessageBox &guiMessageBox);

        void showDialogList(const BasePlayer::GUIMessageBox &guiMessageBox);

        void showServerBrowser();
        void requestShowBrowser();
        void destroyServerBrowser();
        gui::ServerBrowserWindow* getServerBrowser() { return mServerBrowser; } // for automation and diagnostics
        gui::PromptDialog* getInputBox() { return mInputBox; } // for automation and diagnostics
        void closeServerBrowser(bool destroyNow = false); // browser removed (at once with destroyNow)
        /// Connects from the shown server browser, as its Connect button does (automation); false if not shown
        bool connectFromBrowser(const std::string& addr);
        /// Server named at start: the browser, on the Character window of that server (name, refusal if any);
        /// with newCharacter, the window to create one (New character... of My characters)
        void openCharacterWindow(const std::string& addr, const std::string& name, const std::string& message,
            bool newCharacter = false);
        /// Started again by "Adjust": goes on with the join of the game before
        void rejoin(const std::string& addr, const ContentAdjust::SignIn& signIn);
        /// A known character signed in again (Continue, My characters): at once with its kept password, else
        /// through its Character window
        void playCharacter(const std::string& addr, const std::string& account);
        /// Main menu: the characters signed in by this client
        void showMyCharacters();
        void closeMyCharacters();
        gui::MyCharactersWindow* getMyCharacters() { return mMyCharacters; } // for automation

        /// Returns 0 if there was no events
        bool pressedKey(int key);

        void changeChatMode();

        bool getChatEditState();
        bool injectChatKeyPress(MyGUI::KeyCode key, MyGUI::Char character);

        void update(float dt);

        void processCustomMessageBoxInput(int pressedButton);

        void WM_UpdateVisible(MWGui::GuiMode mode);

        void updatePlayersMarkers(MWGui::LocalMapBase *localMapBase);
        void updateGlobalMapMarkerTooltips(MWGui::MapWindow *pWindow);
        // Automation: player marker widgets drawn on this local map
        size_t drawnPlayerMarkers(MWGui::LocalMapBase *localMapBase) const;

        ESM::CustomMarker createMarker(const RakNet::RakNetGUID &guid);
        gui::PlayerMarkerCollection mPlayerMarkers;
    private:
        void setGlobalMapMarkerTooltip(MWGui::MapWindow *mapWindow ,MyGUI::Widget* markerWidget, int x, int y);

    private:
        gui::ChatWindow *mChat;
        int keySay;
        int keyChatMode;

        long id;
        gui::PromptDialog *mInputBox; // text or password box opened by the server
        gui::ListDialog *mListBox;
        gui::ServerBrowserWindow *mServerBrowser;
        gui::MyCharactersWindow *mMyCharacters;
        bool mPendingShowBrowser;
        void onInputBoxDone(std::string textInput);
        //MyGUI::Widget *oldFocusWidget, *currentFocusWidget;
    };
}

#endif //OPENMW_MWMP_GUICONTROLLER_HPP
