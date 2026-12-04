#ifndef OPENMW_GUISERVERBROWSER_HPP
#define OPENMW_GUISERVERBROWSER_HPP

#include <thread>
#include <atomic>
#include <map>
#include <mutex>
#include <vector>
#include <string>

#include <RakPeerInterface.h>

#include <MyGUI_Button.h>
#include <MyGUI_EditBox.h>
#include <MyGUI_ListBox.h>
#include <MyGUI_TextBox.h>

#include "apps/openmw/mwgui/windowbase.hpp"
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

    class GUIServerBrowser : public MWGui::WindowModal
    {
    public:
        GUIServerBrowser();
        ~GUIServerBrowser() override;

        void refresh();

        // Same path as the Connect button (gym command "connect", P115)
        void doConnect(const std::string& addr);

        // T108b: same paths as the buttons (gym command "browser")
        void cancel();
        bool addFavorite(const std::string& addr);
        bool removeFavorite(const std::string& addr);
        void setShowIncompatible(bool show);
        // T108b: one line per listed server, then the status, the filter and the favourites (gym command "browser")
        std::string describe() const;

    private:
        MyGUI::ListBox*      mServerList;
        MyGUI::TextBox*      mColHeaderVersion;
        MyGUI::TextBox*      mColHeaderPlayers;
        MyGUI::TextBox*      mColHeaderPing;
        MyGUI::TextBox*      mColHeaderGamemode;
        MyGUI::TextBox*      mServerName;
        MyGUI::TextBox*      mServerPlayers;
        MyGUI::TextBox*      mServerGamemode;
        MyGUI::TextBox*      mServerPing;
        MyGUI::ListBox*      mPlayerList;
        MyGUI::EditBox*      mEditAddress;
        MyGUI::Button*       mButtonRefresh;
        MyGUI::Button*       mButtonConnect;
        MyGUI::Button*       mButtonCancel;
        MyGUI::Button*       mButtonAddFavorite;
        MyGUI::Button*       mButtonRemoveFavorite;
        MyGUI::Button*       mButtonFilter;
        MyGUI::TextBox*      mStatusLabel;

        std::vector<BrowserServerEntry> mServers;       // main-thread only
        std::vector<BrowserServerEntry> mPendingServers; // written by query thread
        std::mutex                       mServersMutex;
        std::thread mQueryThread;
        std::atomic<bool> mQueryDone { false };
        std::atomic<bool> mQueryRunning { false };
        std::atomic<bool> mPingDone { false };
        std::map<std::string, int> mPendingPings;
        float mPingTimer { 0.f };
        int mSelectedIndex { -1 };

        // T108b: favourites and filter, kept in mwnet-browser.cfg next to tes3mp-client.cfg (our config folder)
        std::vector<std::string> mFavorites;
        bool mShowIncompatible { false };
        bool mRefreshPending { false };
        std::string mError; // last refusal or failure, shown until the next refresh or connection
        MyGUI::IntSize mViewSize; // P176: recentred when the game window size changes

        void loadPreferences();
        void savePreferences() const;
        void showError(const std::string& error);
        void updateStatus();
        void onAddFavoriteClicked(MyGUI::Widget* sender);
        void onRemoveFavoriteClicked(MyGUI::Widget* sender);
        void onFilterClicked(MyGUI::Widget* sender);

        void onServerSelected(MyGUI::ListBox* sender, size_t index);
        void startPingRefresh();
        void onRefreshClicked(MyGUI::Widget* sender);
        void onConnectClicked(MyGUI::Widget* sender);
        void onCancelClicked(MyGUI::Widget* sender);

        void startQuery();
        void populateList();
        void updateDetails(size_t index);

        void onFrame(float dt) override;
    };
}

#endif // OPENMW_GUISERVERBROWSER_HPP
