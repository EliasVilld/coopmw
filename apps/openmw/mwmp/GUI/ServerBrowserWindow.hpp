#ifndef OPENMW_MWMP_GUI_SERVERBROWSERWINDOW_HPP
#define OPENMW_MWMP_GUI_SERVERBROWSERWINDOW_HPP

#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <vector>
#include <memory>
#include <string>

#include <RakPeerInterface.h>

#include <MyGUI_Button.h>
#include <MyGUI_EditBox.h>
#include <MyGUI_ListBox.h>
#include <MyGUI_ScrollView.h>
#include <MyGUI_TabControl.h>
#include <MyGUI_TextBox.h>

#include "apps/openmw/mwgui/windowbase.hpp"
#include "Widgets.hpp"
#include "CharacterDialog.hpp"
#include "PromptDialog.hpp"
#include "RequiredModsDialog.hpp"
#include "../ContentAdjust.hpp"
#include "../InstalledFilesWatch.hpp"
#include "ServerDetailsWindow.hpp"
#include "ServerRules.hpp"
#include <components/openmw-mp/Master/MasterData.hpp>

// The join goes on at each frame (isJoining, finishJoining, cancelJoining)
#define MWMP_BROWSER_STEPPED_JOIN 1

namespace mwmp::gui
{
    struct ServerEntry
    {
        std::string              addr;  // "host:port"
        RakNet::SystemAddress    addrRak;
        QueryData                queryData;
        int                      ping = -1;
        // version and protocol (protocol -1: unknown, the server did not answer our ping)
        std::string              version;
        int                      protocol = -1;
        bool                     compatible = false;
        bool                     favorite = false;
        bool                     fromMaster = false; // given by the master server
        bool                     offline = false; // a favourite that did not answer
        std::string              description; // given by the server (rule "description")
    };

    // result shared with the query of the list, which may finish after the browser is destroyed
    struct ListQuery
    {
        std::mutex mutex;
        std::vector<ServerEntry> servers;
        bool masterAnswered = true;
        std::atomic<bool> done { false };
    };

    // state shared with the ping thread, which may finish after the browser is destroyed
    struct PingState
    {
        std::mutex mutex;
        std::map<std::string, int> results;
        std::atomic<bool> running { false };
        std::atomic<bool> done { false };
        std::atomic<bool> closed { false };
    };

    // state shared with the detached thread of the Test button of Direct connect (one server pinged)
    struct DirectTestState
    {
        std::mutex mutex;
        std::string addr;
        int ping = -1;
        std::string answer; // ping answer of the server, empty: none
        std::atomic<bool> running { false };
        std::atomic<bool> done { false };
    };

    class ServerBrowserWindow : public MWGui::WindowModal
    {
    public:
        enum class Tab
        {
            Internet = 0,
            Favorites = 1,
            Direct = 2
        };

        ServerBrowserWindow();
        ~ServerBrowserWindow() override;

        void refresh();

        // Same path as the Join button (automation)
        void doConnect(const std::string& addr);
        gui::PromptDialog& getConnectDialog() { return *mConnectDialog; } // test hooks
        gui::CharacterDialog& getCharacterDialog() { return *mCharacterDialog; } // test hooks
        // Character window of a server named at start (--connect): the name given, the reason of a refusal
        void askCharacterAt(const std::string& addr, const std::string& name, const std::string& message);
        // Character window to create one on that server (New character... of My characters)
        void newCharacterAt(const std::string& addr) { askCharacter(addr, "", "", "", true); }
        // A known character (CharacterRegistry): signed in at once with its kept password, else askCharacterAt
        // serverPassword: just typed; empty, the kept one
        void playCharacter(
            const std::string& addr, const std::string& account, const std::string& serverPassword = "");
        // After "Restart and join": signed in at once if the password is to be kept, else the Character window
        void rejoin(const std::string& addr, const ContentAdjust::SignIn& signIn);
        std::string serverNameOf(const std::string& addr) const; // from the list, else as kept
        bool isAskingPassword() const { return mConnectDialog->isOpen() && mConnectDialog->getOptions().input; } // test hooks
        void clickJoin() { onJoinClicked(nullptr); } // same path as the Join button (test hooks)
        bool clickDetails(); // same path as the Details button; false when no server is selected (test hooks)
        gui::ServerDetailsWindow& getDetailsWindow() { return *mDetailsWindow; } // test hooks
        gui::RequiredModsDialog& getRequiredModsDialog() { return *mRequiredModsDialog; } // test hooks
        // "Adjust" and "Restart and join" in one go; the result in English (test hooks)
        std::string adjustAndConnect();
        bool isPreparing() const { return mAdjustPlan != nullptr; } // the window shows the adjusted list
        const std::string& getError() const { return mError; } // last refusal or failure, one line (test hooks)
        // A connection under way (the Connecting window), advanced at each frame; Cancel stops it
        bool isJoining() const { return mJoining; }
        void finishJoining(); // waits for its end (test hooks)
        void cancelJoining(); // same path as the Cancel button of the Connecting window

        // same paths as the buttons and tabs (automation)
        void cancel();
        bool addFavorite(const std::string& addr);
        bool removeFavorite(const std::string& addr);
        void setShowIncompatible(bool show);
        void selectTab(Tab tab);
        bool selectServer(const std::string& addr);
        // A server added to the list as the master server gives it, without asking anyone (test hooks)
        void addTestServer(const ServerEntry& entry);
        // Same path as the button of the card's link at this place; the question it asks (test hooks)
        bool clickCardLink(size_t index);
        gui::PromptDialog& getLinkDialog() { return *mLinkDialog; }
        // Sort by column; "default" = favourites, players, ping; kept in mwnet-browser.cfg
        bool setSort(const std::string& column, bool ascending);
        bool pingNow(); // ping refresh started at once (automation); false when none runs (no server, or a query)
        // same paths as the widgets (automation): a key on the server list, a header click, a click on the check box
        bool pressKey(const std::string& key);
        bool clickHeader(const std::string& column);
        void clickFilterCheck();
        // On screen, the incompatible check box: its box, else its caption (a click injected there, test hooks)
        MyGUI::IntPoint filterCheckPoint(bool onBox) const;
        bool clickRefresh(); // same path as the Refresh button; false while it is greyed (a query runs)
        // window fitted as on a screen of this size (automated tests on a large screen); 0x0: the real one
        void fitToTestView(const MyGUI::IntSize& view);
        void savePreferences() const; // sort and filter kept like the user's clicks
        // Direct connect, same paths as its fields and buttons (automation)
        void setDirectAddress(const std::string& addr); // "host:port" or "host" (port kept)
        bool clickDirectTest(); // false: the fields do not give a server address
        void clickDirectJoin();
        bool clickDirectFavorite();
        bool clickRecent(size_t index); // fills the fields with this recent address and tests it
        // tab, selection and card, then one line per listed server (automation)
        std::string describe() const;

        void onOpen() override;

    private:
        MyGUI::TabControl*   mTabs;
        MyGUI::Widget*       mListPanel;
        MyGUI::Widget*       mDirectPanel;
        MyGUI::Widget*       mCard;
        Tes3mpRowList*        mServerList;
        MyGUI::TextBox*      mCardName;
        MyGUI::TextBox*      mCardAddress;
        MyGUI::TextBox*      mCardVersion;
        MyGUI::TextBox*      mCardCompat;
        MyGUI::TextBox*      mCardPlayers;
        MyGUI::TextBox*      mCardPing;
        MyGUI::TextBox*      mCardMode;
        MyGUI::TextBox*      mCardPassword;
        MyGUI::TextBox*      mCardModded;
        MyGUI::TextBox*      mCardLanguage;
        MyGUI::EditBox*      mCardDescription;
        MyGUI::TextBox*      mEmptyLabel;
        MyGUI::Colour        mCardPlayersColour; // as in the layout, red when the server is full
        MyGUI::EditBox*      mEditHost;
        MyGUI::EditBox*      mEditPort;
        MyGUI::Button*       mButtonDirectTest;
        MyGUI::TextBox*      mTestTitle;
        MyGUI::TextBox*      mTestVersion;
        MyGUI::TextBox*      mTestCompat;
        MyGUI::TextBox*      mTestPlayers;
        MyGUI::TextBox*      mTestPassword;
        MyGUI::TextBox*      mTestPing;
        MyGUI::Button*       mButtonTestDetails;
        Tes3mpRowList*        mRecentList;
        MyGUI::TextBox*      mRecentEmpty;
        MyGUI::Button*       mButtonRefresh;
        MyGUI::Button*       mButtonJoin;
        MyGUI::Button*       mButtonCancel;
        MyGUI::Button*       mButtonFavorite;
        MyGUI::Button*       mButtonDetails;
        // the player's characters known on the selected server (CharacterRegistry), newest first
        MyGUI::TextBox*      mCardCharacters;
        std::vector<std::string> mCardAccounts;
        bool                 mFavoriteCaptionRemove{ false }; // the card's favourite button removes
        MyGUI::Button*       mButtonDirectJoin;
        MyGUI::Button*       mButtonDirectFavorite;
        Tes3mpCheckBox*       mFilterCheck;
        MyGUI::TextBox*      mStatusLabel;

        std::vector<ServerEntry> mServers;       // main-thread only
        bool                             mMasterAnswered { true };
        bool                             mMasterConfigured { true }; // a master server address is set
        std::shared_ptr<ListQuery> mQuery;
        bool mQueryRunning { false };
        std::shared_ptr<PingState> mPing;
        float mPingTimer { 0.f };

        std::vector<size_t> mListed; // indexes in mServers of the listed rows, in their order
        std::string mSelectedAddr; // selection kept by address across refreshes and tabs
        Tab mTab { Tab::Internet };

        // favourites and filter, kept in mwnet-browser.cfg next to tes3mp-client.cfg (ClientSettings::folder)
        std::vector<std::string> mFavorites;
        std::vector<std::string> mRecent; // last servers joined, newest first (5 at most)
        // Direct connect test: running in its thread, then its result (main thread)
        std::shared_ptr<DirectTestState> mDirectTest;
        enum class TestState { Idle, Running, Answered, Silent };
        TestState mTestState { TestState::Idle };
        std::string mTestAddr;
        ServerEntry mTestEntry; // the server as its answer gives it
        bool mShowIncompatible { false };
        bool mRefreshPending { false };
        // last refusal or failure, shown until its window is closed, the next refresh or the next connection
        std::string mError;
        bool mErrorInWindow = false; // shown in full in mConnectDialog
        // Small modal window over the browser: the server password (masked, OK / Cancel) or a connection error (OK)
        std::unique_ptr<gui::PromptDialog> mConnectDialog;
        std::unique_ptr<gui::PromptDialog> mLinkDialog; // before a link of the card is opened
        std::unique_ptr<gui::LinkRows> mCardLinks; // the server's rules giving a web address
        std::unique_ptr<gui::CharacterDialog> mCharacterDialog;
        // with newCharacter, Create only (no list of the known characters)
        void askCharacter(const std::string& addr, const std::string& password, const std::string& name = "",
            const std::string& message = "", bool newCharacter = false);
        // Server password typed (empty: the kept one, else the configured one); playedAccount: without the Character window
        void connectNow(const std::string& addr, const std::string& typedPassword, const std::string& playedAccount = "");
        void signInAgain(const std::string& addr, const std::string& reason); // wrong password: same connection
        void onConnected(const std::string& addr, const std::string& password);
        bool mJoining = false;
        std::string mJoiningAddr;
        std::string mJoiningPassword;
        void startJoining(const std::string& addr, const std::string& password);
        void showConnecting(const std::string& addr);
        // The IP address of a server's host name, looked up in the background behind the Connecting window, then found
        // is called with it; an unknown name is reported. At once for an IP address
        struct HostLookup
        {
            std::mutex mutex;
            std::string ip; // empty: unknown name
            std::atomic<bool> done { false };
        };
        std::shared_ptr<HostLookup> mHostLookup;
        std::function<void(const std::string&)> mHostFound;
        void lookUpHost(const std::string& addr, std::function<void(const std::string& ip)> found);
        void stepHostLookup();
        void signInCharacter(const std::string& addr, const std::string& account, const std::string& serverPassword);
        void stepJoining();
        std::unique_ptr<gui::ServerDetailsWindow> mDetailsWindow;
        // Refusal for missing required mods: the mods, their links (instead of the connection error window)
        std::unique_ptr<gui::RequiredModsDialog> mRequiredModsDialog;
        bool showRequiredMods(const std::string& title);
        void fillRequiredMods(bool opening, const std::string& title);
        std::vector<RequiredModProblem> mShownModProblems;
        // Refusal for the data files, in the same window
        bool showDataFiles(const std::string& title);
        void fillDataFiles(bool opening, const std::string& title);
        // That window follows the mods installed meanwhile
        InstalledFilesWatch mInstalledFiles;
        void watchInstalledFiles();
        void stepInstalledFiles();
        // "Adjust": the same window shows the adjusted list while the files are verified, one per frame, then
        // "Restart and join" starts the game again with it
        bool makeAdjustPlan(bool verifyNow, ContentAdjust::Plan& plan) const;
        void offerAdjust(const ContentAdjust::Plan& plan);
        void startPreparation();
        void stepPreparation();
        void updatePreparation();
        void restartAdjusted();
        bool relaunchAdjusted(const ContentAdjust::Plan& plan, const std::string& addr, int changes);
        std::unique_ptr<ContentAdjust::Plan> mAdjustPlan; // while preparing
        std::string mAdjustAddr;
        int mAdjustChanges = 0;       // told in the game once started again
        bool mAdjustReported = false; // end of the verification logged
        std::string mConnectErrorCode; // code of the error shown in it (support)
        std::string describeConnectDialog() const; // test hooks: mode, title, message, masked length
        std::string mStatusText; // whole status (the label may be cut)
        std::string mPendingReport; // error read while hidden, shown when the browser opens
        MyGUI::IntSize mViewSize; // recentred when the game window size changes
        float mRefreshAnim { 0.f }; // time of the running query, for the dots of "Refreshing"
        int mRefreshDots { 1 };
        MyGUI::IntSize mTestView; // screen size given by automated tests, 0x0: none
        std::string mListMaster; // master server of the list ("host:port")
        std::string mUpdatedAt; // time of the last list received ("HH:MM"), shown in the status line

        void loadPreferences();
        void showError(const std::string& error);
        void reportError(const std::string& error, bool status = true); // status line and modal window; wrong password: asked again
        // Then that known character, if any; remember: the check box to keep the password starts checked
        void askPassword(const std::string& addr, const std::string& account = "", bool remember = false);
        void connectWith(const std::string& addr, const std::string& password);
        bool needsPassword(const std::string& addr) const;
        void updateStatus();
        bool isRefreshFailed() const { return mMasterConfigured && !mMasterAnswered; }
        void setStatus(const std::string& text); // one line, "..." when longer
        void updateRefreshing(float dt); // dots and greyed Refresh while a query runs
        void fitToScreen(); // drawn at 1089x642, made smaller on a smaller screen, then centred
        void placeCardButtons(); // Details beside Join, the favourite button on the left, none over another
        std::string describeCardButtons() const;
        bool isFavorite(const std::string& addr) const;
        const ServerEntry* selectedEntry() const;
        std::string compatibilityText(const ServerEntry& sd) const;
        std::string emptyText() const;

        void onTabChanged(MyGUI::TabControl* sender, size_t index);
        void onSelectionChanged(Tes3mpRowList* sender, const std::string& addr);
        void onRowActivated(Tes3mpRowList* sender, const std::string& addr);
        void onSortChanged(Tes3mpRowList* sender, const std::string& column, bool ascending);
        void onUnhandledKey(Tes3mpRowList* sender, MyGUI::KeyCode key);
        void onFavoriteClicked(MyGUI::Widget* sender);
        void onDetailsClicked(MyGUI::Widget* sender);
        void updateCardCharacters(const std::string& addr); // the names, from CharacterRegistry
        // "Modded" of the card: the number of required mods, asked to the selected server with its details (no
        // connection), once per list received; -1: no answer
        std::map<std::string, int> mModCounts;
        std::set<std::string> mModCountsAsked;
        // Language of the Morrowind of a server that gave its details (known code, or empty)
        std::map<std::string, std::string> mLanguages;
        std::map<std::string, std::shared_ptr<ServerDetailsQuery>> mModQueries;
        void askModCount(const std::string& addr);
        void pollModQueries();
        std::string moddedCaption(const std::string& addr) const;
        void onDirectJoinClicked(MyGUI::Widget* sender);
        void onDirectFavoriteClicked(MyGUI::Widget* sender);
        void onDirectTestClicked(MyGUI::Widget* sender);
        void onTestDetailsClicked(MyGUI::Widget* sender);
        void onDirectEditAccept(MyGUI::EditBox* sender);
        void onDirectEditChanged(MyGUI::EditBox* sender);
        void onRecentSelected(Tes3mpRowList* sender, const std::string& addr);
        void onRecentActivated(Tes3mpRowList* sender, const std::string& addr);
        std::string directAddress() const; // "host:port" from the fields, empty when they do not give one
        void addRecent(const std::string& addr);
        void populateRecent();
        void updateDirectTest();
        std::string describeDirect() const;
        void onFilterChanged(Tes3mpCheckBox* sender, bool checked);
        std::string sortText() const;
        void onRefreshClicked(MyGUI::Widget* sender);
        void onJoinClicked(MyGUI::Widget* sender);
        void onCancelClicked(MyGUI::Widget* sender);

        void startPingRefresh();
        void startQuery();
        void populateList(bool keepScroll = false); // keepScroll: new data for the list shown
        void updateSelection(bool keepScroll = false);
        void updateDetails();

        void onFrame(float dt) override;
    };
}

#endif // OPENMW_MWMP_GUI_SERVERBROWSERWINDOW_HPP
