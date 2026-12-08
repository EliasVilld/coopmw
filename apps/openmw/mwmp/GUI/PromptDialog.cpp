#include "PromptDialog.hpp"

#include <algorithm>

#include <MyGUI_InputManager.h>
#include <MyGUI_LayerManager.h>
#include <MyGUI_Window.h>

#include "apps/openmw/mwbase/environment.hpp"
#include "apps/openmw/mwbase/windowmanager.hpp"

#include "Widgets.hpp"

namespace mwmp::gui
{
    PromptDialog::PromptDialog(const std::string& layout)
        : WindowModal(layout)
    {
        mMessageBox = findOptional("MessageBox");
        getWidget(mMessage, "Message");
        getWidget(mOkButton, "OkButton");
        mDefaultOkCaption = mOkButton->getCaption();
        mDefaultOkWidth = mOkButton->getWidth();
        MyGUI::Widget* widget = findOptional("InputLabel");
        mInputLabel = widget != nullptr ? widget->castType<MyGUI::TextBox>() : nullptr;
        widget = findOptional("InputEdit");
        mInputEdit = widget != nullptr ? widget->castType<MyGUI::EditBox>() : nullptr;
        widget = findOptional("CheckBox");
        mCheckBox = widget != nullptr ? widget->castType<Tes3mpCheckBox>() : nullptr;
        widget = findOptional("CancelButton");
        mCancelButton = widget != nullptr ? widget->castType<MyGUI::Button>() : nullptr;
        widget = findOptional("Note");
        mNote = widget != nullptr ? widget->castType<MyGUI::TextBox>() : nullptr;

        mOkButton->eventMouseButtonClick += MyGUI::newDelegate(this, &PromptDialog::onOkClicked);
        if (mCancelButton != nullptr)
            mCancelButton->eventMouseButtonClick += MyGUI::newDelegate(this, &PromptDialog::onCancelClicked);
        if (mInputEdit != nullptr)
            mInputEdit->eventEditSelectAccept += MyGUI::newDelegate(this, &PromptDialog::onInputAccepted);
    }

    MyGUI::Widget* PromptDialog::findOptional(std::string_view name) const
    {
        return mMainWidget->findWidget(mPrefix + std::string(name));
    }

    void PromptDialog::open(const Options& options, Accepted accepted, Cancelled cancelled)
    {
        mOptions = options;
        mAccepted = std::move(accepted);
        mCancelled = std::move(cancelled);
        mOpen = true;

        if (!options.title.empty() && mMainWidget->castType<MyGUI::Window>(false) != nullptr)
            setTitle(options.title);
        mMessage->setCaption(options.messageTags ? MyGUI::UString(options.message)
                                                 : MyGUI::TextIterator::toTagsString(options.message));
        const bool input = options.input && mInputEdit != nullptr;
        if (mInputLabel != nullptr)
            mInputLabel->setVisible(input);
        if (mInputEdit != nullptr)
        {
            mInputEdit->setVisible(input);
            mInputEdit->setEditPassword(options.masked);
            mInputEdit->setCaption("");
        }
        if (mCheckBox != nullptr)
        {
            mCheckBox->setVisible(!options.check.empty());
            mCheckBox->setCaption(options.check);
            mCheckBox->setChecked(options.checked);
            setTextToolTip(mCheckBox, options.checkTip);
        }
        mOkButton->setCaption(options.okCaption.empty() ? mDefaultOkCaption : MyGUI::UString(options.okCaption));
        if (mCancelButton != nullptr)
            mCancelButton->setVisible(options.cancel);
        if (mNote != nullptr)
            mNote->setCaption(MyGUI::UString(options.note));

        arrange();
        if (!isVisible())
            setVisible(true);
        MyGUI::LayerManager::getInstance().upLayerItem(mMainWidget);
        focus();
    }

    void PromptDialog::arrange()
    {
        if (mMessageBox == nullptr)
            return;
        const bool input = mOptions.input && mInputEdit != nullptr;
        const bool cancel = mOptions.cancel && mCancelButton != nullptr;

        // Height from the message (long refusals), then the input row and the buttons below it
        MyGUI::EditBox* edit = mMessage->castType<MyGUI::EditBox>(false);
        const int textHeight
            = std::max(edit != nullptr ? edit->getTextSize().height : mMessage->getTextSize().height, 20);
        mMessageBox->setSize(mMessageBox->getWidth(), textHeight + 12);
        int y = mMessageBox->getBottom() + WIDGET_SPACING;
        if (input)
        {
            if (mInputLabel != nullptr)
                mInputLabel->setPosition(mInputLabel->getLeft(), y);
            mInputEdit->setPosition(mInputEdit->getLeft(), y);
            y += mInputEdit->getHeight() + WIDGET_SPACING;
        }
        if (mCheckBox != nullptr && !mOptions.check.empty())
        {
            mCheckBox->setPosition(mCheckBox->getLeft(), y);
            y = mCheckBox->getBottom() + WIDGET_SPACING;
        }
        // A caption of its own may be longer than OK
        mOkButton->setSize(std::max(mDefaultOkWidth, mOkButton->getTextSize().width + 24), mOkButton->getHeight());
        // Buttons centred, as the game's confirmation windows: OK, then Cancel
        const int buttons = mOkButton->getWidth() + (cancel ? BUTTON_SPACING + mCancelButton->getWidth() : 0);
        const int left = mMessageBox->getLeft() + (mMessageBox->getWidth() - buttons) / 2;
        mOkButton->setPosition(left, y);
        if (cancel)
            mCancelButton->setPosition(left + mOkButton->getWidth() + BUTTON_SPACING, y);
        const MyGUI::IntSize client = mMainWidget->getClientCoord().size();
        const MyGUI::IntSize outer = mMainWidget->getSize();
        mMainWidget->setSize(
            outer.width, outer.height - client.height + y + mOkButton->getHeight() + WINDOW_PADDING);
        center();
    }

    void PromptDialog::focus()
    {
        const bool input = mOptions.input && mInputEdit != nullptr;
        MWBase::Environment::get().getWindowManager()->setKeyFocusWidget(
            input ? static_cast<MyGUI::Widget*>(mInputEdit) : mOkButton);
    }

    void PromptDialog::onOpen()
    {
        WindowModal::onOpen();
        focus();
    }

    void PromptDialog::close()
    {
        mOpen = false;
        mAccepted = nullptr;
        mCancelled = nullptr;
        if (isVisible())
            setVisible(false);
    }

    std::string PromptDialog::inputText() const
    {
        if (mInputEdit == nullptr)
            return std::string();
        return mOptions.rawInput ? mInputEdit->getCaption().asUTF8() : mInputEdit->getOnlyText().asUTF8();
    }

    void PromptDialog::setInput(const std::string& text)
    {
        if (mInputEdit != nullptr)
            mInputEdit->setCaption(MyGUI::TextIterator::toTagsString(text));
    }

    bool PromptDialog::getChecked() const
    {
        return mCheckBox != nullptr && !mOptions.check.empty() && mCheckBox->getChecked();
    }

    void PromptDialog::setChecked(bool checked)
    {
        if (mCheckBox != nullptr && !mOptions.check.empty() && mCheckBox->getChecked() != checked)
            mCheckBox->toggle();
    }

    std::string PromptDialog::focusedPart() const
    {
        const MyGUI::Widget* focus = MyGUI::InputManager::getInstance().getKeyFocusWidget();
        if (focus != nullptr && focus == mInputEdit)
            return "input";
        return focus == mOkButton ? "ok" : "other";
    }

    void PromptDialog::finish(bool ok)
    {
        if (!mOpen)
            return;
        const bool input = mOptions.input && mInputEdit != nullptr;
        const std::string text = input ? inputText() : std::string();
        if (ok && input && !mOptions.allowEmpty && text.empty())
        {
            focus(); // nothing typed: the window stays
            return;
        }
        Accepted accepted = std::move(mAccepted);
        Cancelled cancelled = std::move(mCancelled);
        close();
        // Called last: they may open the window again (an error, then the password)
        if (ok && accepted)
            accepted(text);
        else if (cancelled)
            cancelled();
    }

    bool PromptDialog::exit()
    {
        if (!mOptions.escape)
            return false;
        finish(false);
        return !mOpen; // opened again by the callback: not hidden
    }

    void PromptDialog::onFrame(float duration)
    {
        WindowModal::onFrame(duration);
        if (mFrameOwner)
            mFrameOwner(duration); // the window below goes on behind this one
    }

    void PromptDialog::onOkClicked(MyGUI::Widget* /*sender*/)
    {
        finish(true);
    }

    void PromptDialog::onCancelClicked(MyGUI::Widget* /*sender*/)
    {
        finish(false);
    }

    void PromptDialog::onInputAccepted(MyGUI::EditBox* /*sender*/)
    {
        finish(true);
    }
}
