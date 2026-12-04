#ifndef OPENMW_GUISERVERBROWSER_HPP
#define OPENMW_GUISERVERBROWSER_HPP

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
#include "GUIWidgets.hpp"
#include <components/openmw-mp/Master/MasterData.hpp>

namespace mwmp
{
    struct BrowserServerEntry
    {
        std::string              addr;  // "host:port"
        RakNet::SystemAddress    addrRak;
        QueryData                queryData;
        int                      ping = -1;
        // T108b: version and protocol (protocol -1: unknown, the server did not answer our ping)
        std::string              version;
        int                      protocol = -1;
        bool                     compatible = false;
        bool                     favorite = false;
    };

    // P177: state shared with the detached ping thread, which may finish after the browser is destroyed
    struct BrowserPingState
    {
        std::mutex mutex;
        std::map<std::string, int> results;
        std::atomic<bool> running { false };
        std::atomic<bool> done { false };
        std::atomic<bool> closed { false };
    };

    class GUIServerBrowser : public MWGui::WindowModal
    {
    public:
        enum class Tab
        {
            Internet = 0,
            Favorites = 1,
            Direct = 2
        };

        GUIServerBrowser();
        ~GUIServerBrowser() override;

        void refresh();

        // Same path as the Join button (gym command "connect", P115)
        void doConnect(const std::string& addr);

        // T108b, N1: same paths as the buttons and tabs (gym command "browser")
        void cancel();
        bool addFavorite(const std::string& addr);
        bool removeFavorite(const std::string& addr);
        void setShowIncompatible(bool show);
        void selectTab(Tab tab);
        bool selectServer(const std::string& addr);
        // N1 (user, 04/12): sort by column; "default" = favourites, players, ping; kept in mwnet-browser.cfg
        bool setSort(const std::string& column, bool ascending);
        bool pingNow(); // P177: ping refresh started at once (gym); false when none runs (no server, or a query)
        // F10: same paths as the widgets (gym): a key on the server list, a header click, a click on the check box
        bool pressKey(const std::string& key);
        bool clickHeader(const std::string& column);
        void clickFilterCheck();
        bool clickRefresh(); // N1b: same path as the Refresh button; false while it is greyed (a query runs)
        // N1b: window fitted as on a screen of this size (gym: the bench screen is large enough); 0x0: the real one
        void fitToTestView(const MyGUI::IntSize& view);
        void savePreferences() const; // F10: gym "sort" and "incompatible" kept like the user's clicks
        // T108b, N1: tab, selection and card, then one line per listed server (gym command "browser")
        std::string describe() const;

        void onOpen() override;

    private:
        MyGUI::TabControl*   mTabs;
        MyGUI::Widget*       mListPanel;
        MyGUI::Widget*       mDirectPanel;
        MyGUI::Widget*       mCard;
        MWNetRowList*        mServerList; // F10
        MyGUI::TextBox*      mCardName;
        MyGUI::TextBox*      mCardAddress;
        MyGUI::TextBox*      mCardVersion;
        MyGUI::TextBox*      mCardCompat;
        MyGUI::TextBox*      mCardPlayers;
        MyGUI::TextBox*      mCardPing;
        MyGUI::TextBox*      mCardMode;
        MyGUI::TextBox*      mCardPassword;
        MyGUI::ListBox*      mPlayerList;
        MyGUI::EditBox*      mEditAddress;
        MyGUI::Button*       mButtonRefresh;
        MyGUI::Button*       mButtonJoin;
        MyGUI::Button*       mButtonCancel;
        MyGUI::Button*       mButtonFavorite;
        MyGUI::Button*       mButtonDirectJoin;
        MyGUI::Button*       mButtonDirectFavorite;
        MWNetCheckBox*       mFilterCheck; // N1 (user, 04/12), F10
        MyGUI::TextBox*      mStatusLabel;

        std::vector<BrowserServerEntry> mServers;       // main-thread only
        std::vector<BrowserServerEntry> mPendingServers; // written by query thread
        std::mutex                       mServersMutex;
        std::thread mQueryThread;
        std::atomic<bool> mQueryDone { false };
        std::atomic<bool> mQueryRunning { false };
        std::shared_ptr<BrowserPingState> mPing; // P177
        float mPingTimer { 0.f };

        std::vector<size_t> mListed; // indexes in mServers of the listed rows, in their order
        std::string mSelectedAddr; // N1: selection kept by address across refreshes and tabs
        Tab mTab { Tab::Internet };

        // T108b: favourites and filter, kept in mwnet-browser.cfg next to tes3mp-client.cfg (our config folder)
        std::vector<std::string> mFavorites;
        bool mShowIncompatible { false };
        bool mRefreshPending { false };
        std::string mError; // last refusal or failure, shown until the next refresh or connection
        MyGUI::IntSize mViewSize; // P176: recentred when the game window size changes
        float mRefreshAnim { 0.f }; // N1b: time of the running query, for the dots of "Refreshing"
        int mRefreshDots { 1 };
        MyGUI::IntSize mTestView; // N1b: screen size given by the gym, 0x0: none
        std::string mUpdatedAt; // N1b: time of the last list received ("HH:MM"), shown in the status line

        void loadPreferences();
        void showError(const std::string& error);
        void updateStatus();
        void updateRefreshing(float dt); // N1b: dots and greyed Refresh while a query runs
        void fitToScreen(); // N1b: drawn at 1089x642, made smaller on a smaller screen, then centred
        bool isFavorite(const std::string& addr) const;
        const BrowserServerEntry* selectedEntry() const;
        std::string compatibilityText(const BrowserServerEntry& sd) const;

        void onTabChanged(MyGUI::TabControl* sender, size_t index);
        void onSelectionChanged(MWNetRowList* sender, const std::string& addr);
        void onRowActivated(MWNetRowList* sender, const std::string& addr);
        void onSortChanged(MWNetRowList* sender, const std::string& column, bool ascending);
        void onUnhandledKey(MWNetRowList* sender, MyGUI::KeyCode key);
        void onFavoriteClicked(MyGUI::Widget* sender);
        void onDirectJoinClicked(MyGUI::Widget* sender);
        void onDirectFavoriteClicked(MyGUI::Widget* sender);
        void onFilterChanged(MWNetCheckBox* sender, bool checked);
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

#endif // OPENMW_GUISERVERBROWSER_HPP
