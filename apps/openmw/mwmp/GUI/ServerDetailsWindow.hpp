#ifndef OPENMW_MWMP_GUI_SERVERDETAILSWINDOW_HPP
#define OPENMW_MWMP_GUI_SERVERDETAILSWINDOW_HPP

#include <atomic>
#include <functional>
#include <memory>
#include <vector>
#include <mutex>
#include <string>

#include <MyGUI_Button.h>
#include <MyGUI_EditBox.h>
#include <MyGUI_ListBox.h>
#include <MyGUI_TextBox.h>

#include <components/openmw-mp/Master/ServerDetails.hpp>

#include "apps/openmw/mwgui/windowbase.hpp"

namespace mwmp::gui
{
    class LinkRows;
    class PromptDialog;
    class Tes3mpRowList;

    // state shared with the detached query thread, which may finish after the window is destroyed
    struct ServerDetailsQuery
    {
        std::mutex mutex;
        ServerDetails details;
        std::atomic<bool> answered { false };
        std::atomic<bool> done { false };
    };

    // Details of a server, opened over the server browser: what the server list gives at once, then the details
    // asked to the server without a connection (players online, whole description, mode, rules)
    class ServerDetailsWindow : public MWGui::WindowModal
    {
    public:
        enum class State
        {
            Closed,
            Asking, // the server list's values shown, the server asked
            Answered, // the server's details shown
            List // the server did not answer: the server list's values stay
        };

        ServerDetailsWindow();
        ~ServerDetailsWindow() override;

        // known: the values of the server list (players count when the list has no names)
        void open(const std::string& addr, const ServerDetails& known, int playerCount, bool answersPings);
        void close();
        bool isOpen() const { return mState != State::Closed; }
        State getState() const { return mState; }

        bool exit() override; // Escape
        // Only the top modal window gets its frame (WindowManager): the browser keeps its own through this
        void setFrameOwner(std::function<void(float)> owner) { mFrameOwner = std::move(owner); }
        void onFrame(float duration) override;

        // state, then the values as shown (automation)
        std::string describe() const;
        // Resized as by its frame (test hooks)
        void setTestSize(const MyGUI::IntSize& size);
        // The mods list (sort, headers, Link buttons) and the question asked by a Link button (test hooks)
        Tes3mpRowList& getModList() { return *mModList; }
        PromptDialog& getConfirmDialog() { return *mConfirm; }
        // Same path as a click on the button of a link (test hook); false when there is no such link shown
        bool clickLink(std::size_t index);

    private:
        MyGUI::TextBox* mName;
        MyGUI::EditBox* mDescription;
        MyGUI::TextBox* mAddress;
        MyGUI::TextBox* mVersion;
        MyGUI::TextBox* mMode;
        MyGUI::TextBox* mPlayers;
        MyGUI::TextBox* mPassword;
        MyGUI::TextBox* mModded;
        MyGUI::TextBox* mLanguage;
        MyGUI::TextBox* mModLabel;
        Tes3mpRowList* mModList;
        std::unique_ptr<LinkRows> mLinks; // the rules giving a web address, above the players and rules lists
        std::unique_ptr<PromptDialog> mConfirm;
        std::vector<ServerDetails::Mod> mMods; // as given by the server, in the order of the list's keys
        MyGUI::ListBox* mPlayerList;
        MyGUI::ListBox* mRuleList;
        MyGUI::TextBox* mPlayerLabel;
        MyGUI::TextBox* mRuleLabel;
        MyGUI::TextBox* mStatus;
        MyGUI::Button* mCloseButton;

        State mState { State::Closed };
        std::string mAddr;
        int mPlayerCount { 0 };
        MyGUI::IntSize mDefaultSize; // of the layout, cut to the screen at each opening
        // vertical places of the layout: the lists' labels, label to list, lists' height, lists to mods label
        int mSectionsTop { 0 };
        int mLabelToList { 0 };
        int mListHeight { 0 };
        int mListsToMods { 0 };
        std::shared_ptr<ServerDetailsQuery> mQuery;
        std::function<void(float)> mFrameOwner;

        // modsKnown: the server gave its required mods (the server list does not: the content files of a TES3MP 0.8.1
        // server stand for them)
        void show(const ServerDetails& details, int playerCount, bool modsKnown);
        void onModLinkClicked(Tes3mpRowList* sender, const std::string& rowKey, const std::string& columnKey);
        void onCloseClicked(MyGUI::Widget* sender);
        void onWindowResized(MyGUI::Window* sender);
        // links, then players two fifths of the width and rules three fifths, then the mods down to the bottom row, at
        // any window size
        void placeLists();
    };
}

#endif // OPENMW_MWMP_GUI_SERVERDETAILSWINDOW_HPP
