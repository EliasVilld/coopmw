#ifndef OPENMW_MWMP_GUI_SERVERBROWSERWINDOW_HPP
#define OPENMW_MWMP_GUI_SERVERBROWSERWINDOW_HPP

#include <thread>
#include <atomic>
#include <map>
#include <mutex>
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
#include "PromptDialog.hpp"
#include <components/openmw-mp/Master/MasterData.hpp>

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
        std::string              description; // given by the server (rule "description")
    };

    // state shared with the detached ping thread, which may finish after the browser is destroyed
    struct PingState
    {
        std::mutex mutex;
        std::map<std::string, int> results;
        std::atomic<bool> running { false };
        std::atomic<bool> done { false };
        std::atomic<bool> closed { false };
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
        bool isAskingPassword() const { return mConnectDialog->isOpen() && mConnectDialog->getOptions().input; } // test hooks
        void clickJoin() { onJoinClicked(nullptr); } // same path as the Join button (test hooks)
        const std::string& getError() const { return mError; } // last refusal or failure, one line (test hooks)

        // same paths as the buttons and tabs (automation)
        void cancel();
        bool addFavorite(const std::string& addr);
        bool removeFavorite(const std::string& addr);
        void setShowIncompatible(bool show);
        void selectTab(Tab tab);
        bool selectServer(const std::string& addr);
        // Sort by column; "default" = favourites, players, ping; kept in mwnet-browser.cfg
        bool setSort(const std::string& column, bool ascending);
        bool pingNow(); // ping refresh started at once (automation); false when none runs (no server, or a query)
        // same paths as the widgets (automation): a key on the server list, a header click, a click on the check box
        bool pressKey(const std::string& key);
        bool clickHeader(const std::string& column);
        void clickFilterCheck();
        bool clickRefresh(); // same path as the Refresh button; false while it is greyed (a query runs)
        // window fitted as on a screen of this size (automated tests on a large screen); 0x0: the real one
        void fitToTestView(const MyGUI::IntSize& view);
        void savePreferences() const; // sort and filter kept like the user's clicks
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
        MyGUI::EditBox*      mCardDescription;
        MyGUI::TextBox*      mEmptyLabel;
        MyGUI::Colour        mCardPlayersColour; // as in the layout, red when the server is full
        MyGUI::ListBox*      mPlayerList;
        MyGUI::EditBox*      mEditAddress;
        MyGUI::Button*       mButtonRefresh;
        MyGUI::Button*       mButtonJoin;
        MyGUI::Button*       mButtonCancel;
        MyGUI::Button*       mButtonFavorite;
        MyGUI::Button*       mButtonDirectJoin;
        MyGUI::Button*       mButtonDirectFavorite;
        Tes3mpCheckBox*       mFilterCheck;
        MyGUI::TextBox*      mStatusLabel;

        std::vector<ServerEntry> mServers;       // main-thread only
        std::vector<ServerEntry> mPendingServers; // written by query thread
        std::mutex                       mServersMutex;
        bool                             mPendingMasterAnswered { true }; // written by the query thread
        bool                             mMasterAnswered { true };
        bool                             mMasterConfigured { true }; // a master server address is set
        std::thread mQueryThread;
        std::atomic<bool> mQueryDone { false };
        std::atomic<bool> mQueryRunning { false };
        std::shared_ptr<PingState> mPing;
        float mPingTimer { 0.f };

        std::vector<size_t> mListed; // indexes in mServers of the listed rows, in their order
        std::string mSelectedAddr; // selection kept by address across refreshes and tabs
        Tab mTab { Tab::Internet };

        // favourites and filter, kept in mwnet-browser.cfg next to tes3mp-client.cfg (ClientSettings::folder)
        std::vector<std::string> mFavorites;
        bool mShowIncompatible { false };
        bool mRefreshPending { false };
        std::string mError; // last refusal or failure, shown until the next refresh or connection
        // Small modal window over the browser: the server password (masked, OK / Cancel) or a connection error (OK)
        std::unique_ptr<gui::PromptDialog> mConnectDialog;
        std::string mConnectErrorCode; // code of the error shown in it (support)
        std::string describeConnectDialog() const; // test hooks: mode, title, message, masked length
        std::string mStatusText; // whole status (the label may be cut)
        std::string mPendingReport; // error read while hidden, shown when the browser opens
        MyGUI::IntSize mViewSize; // recentred when the game window size changes
        float mRefreshAnim { 0.f }; // time of the running query, for the dots of "Refreshing"
        int mRefreshDots { 1 };
        MyGUI::IntSize mTestView; // screen size given by automated tests, 0x0: none
        std::string mUpdatedAt; // time of the last list received ("HH:MM"), shown in the status line

        void loadPreferences();
        void showError(const std::string& error);
        void reportError(const std::string& error, bool status = true); // status line and modal window; wrong password: asked again
        void askPassword(const std::string& addr);
        void connectWith(const std::string& addr, const std::string& password);
        bool needsPassword(const std::string& addr) const;
        void updateStatus();
        void setStatus(const std::string& text); // one line, "..." when longer
        void updateRefreshing(float dt); // dots and greyed Refresh while a query runs
        void fitToScreen(); // drawn at 1089x642, made smaller on a smaller screen, then centred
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
        void onDirectJoinClicked(MyGUI::Widget* sender);
        void onDirectFavoriteClicked(MyGUI::Widget* sender);
        void onFilterChanged(Tes3mpCheckBox* sender, bool checked);
        std::string sortText() const;
        void onRefreshClicked(MyGUI::Widget* sender);
        void onJoinClicked(MyGUI::Widget* sender);
        void onCancelClicked(MyGUI::Widget* sender);

        void startPingRefresh();
        void startQuery();
        void populateList();
        void updateSelection();
        void updateDetails();

        void onFrame(float dt) override;
    };
}

#endif // OPENMW_MWMP_GUI_SERVERBROWSERWINDOW_HPP
