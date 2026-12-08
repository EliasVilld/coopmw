#ifndef OPENMW_MWMP_GUI_PROMPTDIALOG_HPP
#define OPENMW_MWMP_GUI_PROMPTDIALOG_HPP

#include <functional>
#include <string>
#include <string_view>

#include <MyGUI_Button.h>
#include <MyGUI_EditBox.h>
#include <MyGUI_TextBox.h>

#include "apps/openmw/mwgui/windowbase.hpp"

namespace mwmp::gui
{
    class Tes3mpCheckBox;

    // Generic modal window of the multiplayer GUI: a title, a message, an optional text field (masked or not),
    // OK and an optional Cancel. Enter in the field or OK accepts, Escape cancels (or is ignored).
    //
    // A layout names its widgets: "Message" and "OkButton" are required; "MessageBox" (frame sized to the
    // message, see arrange()), "InputLabel", "InputEdit", "CheckBox", "CancelButton" and "Note" are optional.
    class PromptDialog : public MWGui::WindowModal
    {
    public:
        struct Options
        {
            std::string title; // title bar (layouts whose main widget is a MyGUI window)
            std::string message;
            bool messageTags = false; // keep the MyGUI colour codes of the message (server texts), else shown as typed
            bool input = false; // text field shown
            bool masked = false; // text field shows stars
            std::string check; // caption of the check box; empty: hidden
            std::string checkTip; // its tool tip
            bool checked = false; // its state when the window opens
            bool cancel = false; // Cancel button shown
            bool escape = true; // Escape cancels; false: ignored (the server waits for an answer)
            bool allowEmpty = true; // false: OK with an empty field keeps the window open
            bool rawInput = false; // answer read with its MyGUI tags (server boxes, hashed as typed), else plain text
            std::string note; // text of the "Note" widget, when the layout has one
            std::string okCaption; // caption of the OK button; empty: the game's OK
        };

        using Accepted = std::function<void(const std::string& text)>;
        using Cancelled = std::function<void()>;

        explicit PromptDialog(const std::string& layout = "tes3mp_prompt_dialog.layout");

        // Shows the window (or refills it when already shown). accepted(text) on OK or Enter; cancelled() on
        // Cancel or Escape, and on OK when there is no accepted callback. Both are called after the window is
        // closed, so they may open it again.
        void open(const Options& options, Accepted accepted, Cancelled cancelled);
        void close(); // hidden without callback
        bool isOpen() const { return mOpen; }
        const Options& getOptions() const { return mOptions; }

        std::string getInput() const { return inputText(); }
        void setInput(const std::string& text);
        // The check box, as left by the player (also once closed); false when hidden
        bool getChecked() const;
        void setChecked(bool checked); // same path as a click
        std::string focusedPart() const; // "input", "ok" or "other" (test hooks)

        // Same paths as the widgets
        void pressOk() { finish(true); }
        void pressCancel() { finish(false); }

        bool exit() override; // Escape
        void onOpen() override;

        // Only the top modal window gets its frame (WindowManager): the window below keeps its own through this
        void setFrameOwner(std::function<void(float)> owner) { mFrameOwner = std::move(owner); }
        void onFrame(float duration) override;

    private:
        // Sizes the window to its content and centres it: the MessageBox frame fits the message, then the input row
        // and the centred buttons go below it. Layouts without a MessageBox (VBox sized by its content) are left as
        // they are.
        void arrange();
        // Text handed to accepted()
        std::string inputText() const;

        MyGUI::Widget* findOptional(std::string_view name) const;

        MyGUI::Widget* mMessageBox; // optional
        MyGUI::TextBox* mMessage;
        MyGUI::TextBox* mInputLabel; // optional
        MyGUI::EditBox* mInputEdit; // optional
        Tes3mpCheckBox* mCheckBox; // optional
        MyGUI::Button* mOkButton;
        MyGUI::UString mDefaultOkCaption;
        int mDefaultOkWidth = 0;
        MyGUI::Button* mCancelButton; // optional
        MyGUI::TextBox* mNote; // optional

        Options mOptions;
        bool mOpen{ false };
        Accepted mAccepted;
        Cancelled mCancelled;
        std::function<void(float)> mFrameOwner;

        void focus();
        void finish(bool ok);
        void onOkClicked(MyGUI::Widget* sender);
        void onCancelClicked(MyGUI::Widget* sender);
        void onInputAccepted(MyGUI::EditBox* sender);
    };
}

#endif // OPENMW_MWMP_GUI_PROMPTDIALOG_HPP
