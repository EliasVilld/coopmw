#ifndef OPENMW_MWMP_GUI_CHARACTERDIALOG_HPP
#define OPENMW_MWMP_GUI_CHARACTERDIALOG_HPP

#include <functional>
#include <string>

#include <MyGUI_Button.h>
#include <MyGUI_EditBox.h>
#include <MyGUI_TextBox.h>

#include "apps/openmw/mwgui/windowbase.hpp"

namespace mwmp::gui
{
    class Tes3mpCheckBox;

    // Character of the player on the server being joined: a name and a password, then Resume (existing character)
    // or Create new. Asked before the connection; the server checks both before the world loads.
    class CharacterDialog : public MWGui::WindowModal
    {
    public:
        enum class Choice { Resume, Create };
        using Chosen = std::function<void(Choice choice, const std::string& name, const std::string& password)>;
        using Cancelled = std::function<void()>;

        CharacterDialog();

        // Shows the window. message: a line above the fields (the server's reason when asked again). With a fixed
        // name (asked again on the same connection), only the password can change and the choice is kept
        void open(const std::string& title, const std::string& message, const std::string& name, bool nameFixed,
            Choice fixedChoice, Chosen chosen, Cancelled cancelled);
        void close(); // hidden without callback
        bool isOpen() const { return mOpen; }
        bool isNameFixed() const { return mNameFixed; }
        std::string getMessage() const;
        std::string getName() const; // as typed
        // Remember the password on this computer: shown where it can be kept, unchecked at each new open (kept
        // when asked again on the same connection)
        bool getRemember() const;

        // Same paths as the widgets (test hooks)
        void setName(const std::string& name);
        void setRemember(bool remember);
        void setPassword(const std::string& password);
        void press(Choice choice) { finish(true, choice); }
        void pressCancel() { finish(false, Choice::Resume); }

        bool exit() override; // Escape cancels
        void onOpen() override;
        void setFrameOwner(std::function<void(float)> owner) { mFrameOwner = std::move(owner); }
        void onFrame(float duration) override;

    private:
        MyGUI::TextBox* mMessage;
        MyGUI::EditBox* mNameEdit;
        MyGUI::EditBox* mPasswordEdit;
        Tes3mpCheckBox* mRememberCheck;
        MyGUI::Button* mResumeButton;
        MyGUI::Button* mCreateButton;
        MyGUI::Button* mCancelButton;
        bool mOpen{ false };
        bool mNameFixed{ false };
        Choice mFixedChoice{ Choice::Resume };
        Chosen mChosen;
        Cancelled mCancelled;
        std::function<void(float)> mFrameOwner;

        void focus();
        void finish(bool ok, Choice choice);
        void onResumeClicked(MyGUI::Widget* sender);
        void onCreateClicked(MyGUI::Widget* sender);
        void onCancelClicked(MyGUI::Widget* sender);
        void onEditAccepted(MyGUI::EditBox* sender);
    };
}

#endif // OPENMW_MWMP_GUI_CHARACTERDIALOG_HPP
