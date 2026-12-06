#ifndef OPENMW_MWMP_GUI_CHARACTERDIALOG_HPP
#define OPENMW_MWMP_GUI_CHARACTERDIALOG_HPP

#include <functional>
#include <string>
#include <vector>

#include <MyGUI_Button.h>
#include <MyGUI_EditBox.h>
#include <MyGUI_ListBox.h>
#include <MyGUI_TextBox.h>

#include "apps/openmw/mwgui/windowbase.hpp"

namespace mwmp::gui
{
    class Tes3mpCheckBox;

    // Character of the player on the server being joined: a name and a password, then Resume (existing character)
    // or Create new. Asked before the connection; the server checks both before the world loads. When this computer
    // knows characters on that server, their list instead: one chosen (its kept password filled in), or a new one.
    class CharacterDialog : public MWGui::WindowModal
    {
    public:
        enum class Choice { Resume, Create };
        using Chosen = std::function<void(Choice choice, const std::string& name, const std::string& password)>;
        using Cancelled = std::function<void()>;
        struct Known
        {
            std::string account;
            bool kept = false; // its password kept on this computer
        };

        CharacterDialog();

        // Shows the window. message: a line above the fields (the server's reason when asked again). With a fixed
        // name (asked again on the same connection), only the password can change and the choice is kept. With
        // singleChoice, the name is free and only fixedChoice is offered (Create, Resume... of a server card)
        void open(const std::string& title, const std::string& message, const std::string& name, bool nameFixed,
            Choice fixedChoice, Chosen chosen, Cancelled cancelled, bool singleChoice = false);
        // Shows the list of the known characters (newest first, the first one chosen): Play, New character and, with
        // otherButton, Other character... (name and password typed, as for a character made on another computer).
        // Played with its kept password: usedKeptPassword() in chosen, and the password given is empty
        void openList(const std::string& title, const std::string& message, const std::vector<Known>& known,
            bool otherButton, Chosen chosen, Cancelled cancelled);
        bool usedKeptPassword() const { return mUsedKept; }
        bool isChoiceShown(Choice choice) const; // its button shown (test hooks)
        // list=<accounts> selected=<account> kept=0|1 buttons=play+new+other, or list=none (test hooks)
        std::string describeList() const;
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
        bool select(const std::string& account); // a character of the list; false when not listed
        bool pressNew(); // New character, Other character... of the list; false when not shown
        bool pressOther();
        void press(Choice choice) { finish(true, choice); }
        void pressCancel() { finish(false, Choice::Resume); }

        bool exit() override; // Escape cancels
        void onOpen() override;
        void setFrameOwner(std::function<void(float)> owner) { mFrameOwner = std::move(owner); }
        void onFrame(float duration) override;

    private:
        MyGUI::TextBox* mMessage;
        MyGUI::TextBox* mNameLabel;
        MyGUI::TextBox* mPasswordLabel;
        MyGUI::ListBox* mList;
        MyGUI::Button* mNewButton;
        MyGUI::Button* mOtherButton;
        MyGUI::EditBox* mNameEdit;
        MyGUI::EditBox* mPasswordEdit;
        Tes3mpCheckBox* mRememberCheck;
        MyGUI::Button* mResumeButton;
        MyGUI::Button* mCreateButton;
        MyGUI::Button* mCancelButton;
        bool mOpen{ false };
        bool mNameFixed{ false };
        std::vector<Known> mKnown;
        bool mListMode{ false };   // the list shown
        bool mFromList{ false };   // New character or Other character... of the list: Cancel goes back to it
        bool mPrefilled{ false };  // the password box shows the kept password of the chosen character
        bool mUsedKept{ false };
        std::string mListMessage;
        int mBaseClientWidth{ 0 }; // the layout's: the window widens only for its buttons
        Choice mFixedChoice{ Choice::Resume };
        Chosen mChosen;
        Cancelled mCancelled;
        std::function<void(float)> mFrameOwner;

        void focus();
        void showFields(bool nameFixed, bool resume, bool create); // the name and password boxes
        void showList();
        void layout(); // rows, buttons and the window's size for what is shown
        void choose(size_t index);
        void finish(bool ok, Choice choice);
        void onResumeClicked(MyGUI::Widget* sender);
        void onCreateClicked(MyGUI::Widget* sender);
        void onCancelClicked(MyGUI::Widget* sender);
        void onEditAccepted(MyGUI::EditBox* sender);
        void onPasswordChanged(MyGUI::EditBox* sender);
        void onListSelected(MyGUI::ListBox* sender, size_t index);
        void onListAccepted(MyGUI::ListBox* sender, size_t index);
        void onNewClicked(MyGUI::Widget* sender);
        void onOtherClicked(MyGUI::Widget* sender);
    };
}

#endif // OPENMW_MWMP_GUI_CHARACTERDIALOG_HPP
