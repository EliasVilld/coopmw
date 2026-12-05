#ifndef OPENMW_MWMP_GUI_SERVERDETAILSWINDOW_HPP
#define OPENMW_MWMP_GUI_SERVERDETAILSWINDOW_HPP

#include <atomic>
#include <functional>
#include <memory>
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

    private:
        MyGUI::TextBox* mName;
        MyGUI::EditBox* mDescription;
        MyGUI::TextBox* mAddress;
        MyGUI::TextBox* mVersion;
        MyGUI::TextBox* mMode;
        MyGUI::TextBox* mPlayers;
        MyGUI::TextBox* mPassword;
        MyGUI::ListBox* mPlayerList;
        MyGUI::ListBox* mRuleList;
        MyGUI::TextBox* mPlayerLabel;
        MyGUI::TextBox* mRuleLabel;
        MyGUI::TextBox* mStatus;
        MyGUI::Button* mCloseButton;

        State mState { State::Closed };
        std::string mAddr;
        int mPlayerCount { 0 };
        std::shared_ptr<ServerDetailsQuery> mQuery;
        std::function<void(float)> mFrameOwner;

        void show(const ServerDetails& details, int playerCount);
        void onCloseClicked(MyGUI::Widget* sender);
        void onWindowResized(MyGUI::Window* sender);
        void placeLists(); // players two fifths of the width, rules three fifths, at any window size
    };
}

#endif // OPENMW_MWMP_GUI_SERVERDETAILSWINDOW_HPP
