#include "CharacterDialog.hpp"

#include <MyGUI_InputManager.h>
#include <MyGUI_LayerManager.h>

#include "../CharacterRegistry.hpp"
#include "Widgets.hpp"

namespace mwmp::gui
{
    CharacterDialog::CharacterDialog()
        : WindowModal("tes3mp_character.layout")
    {
        getWidget(mMessage, "Message");
        getWidget(mNameEdit, "NameEdit");
        getWidget(mPasswordEdit, "PasswordEdit");
        getWidget(mRememberCheck, "RememberCheck");
        getWidget(mResumeButton, "ResumeButton");
        getWidget(mCreateButton, "CreateButton");
        getWidget(mCancelButton, "CancelButton");

        mPasswordEdit->setEditPassword(true);
        mRememberCheck->setVisible(CharacterRegistry::canKeepPasswords());
        setTextToolTip(mRememberCheck, "Kept on this computer, readable only by your Windows account.");
        // as tall as its rows: the buttons (their height follows the font) WIDGET_SPACING under the last one
        const int rowsBottom = (mRememberCheck->getVisible() ? mRememberCheck : static_cast<MyGUI::Widget*>(mPasswordEdit))
                                   ->getBottom();
        const int clientHeight = rowsBottom + WIDGET_SPACING + mResumeButton->getHeight() + WINDOW_PADDING;
        mMainWidget->setSize(mMainWidget->getWidth(),
            mMainWidget->getHeight() - mMainWidget->getClientCoord().height + clientHeight);
        mResumeButton->eventMouseButtonClick += MyGUI::newDelegate(this, &CharacterDialog::onResumeClicked);
        mCreateButton->eventMouseButtonClick += MyGUI::newDelegate(this, &CharacterDialog::onCreateClicked);
        mCancelButton->eventMouseButtonClick += MyGUI::newDelegate(this, &CharacterDialog::onCancelClicked);
        mNameEdit->eventEditSelectAccept += MyGUI::newDelegate(this, &CharacterDialog::onEditAccepted);
        mPasswordEdit->eventEditSelectAccept += MyGUI::newDelegate(this, &CharacterDialog::onEditAccepted);
    }

    void CharacterDialog::open(const std::string& title, const std::string& message, const std::string& name,
        bool nameFixed, Choice fixedChoice, Chosen chosen, Cancelled cancelled)
    {
        mChosen = std::move(chosen);
        mCancelled = std::move(cancelled);
        mNameFixed = nameFixed;
        mFixedChoice = fixedChoice;
        mOpen = true;

        setTitle(title);
        mMessage->setCaption(MyGUI::TextIterator::toTagsString(message));
        mNameEdit->setCaption(MyGUI::TextIterator::toTagsString(name));
        mNameEdit->setEditReadOnly(nameFixed);
        mPasswordEdit->setCaption("");
        if (!nameFixed)
            mRememberCheck->setChecked(false);
        // Asked again: one button goes on with the choice made, the other is hidden
        mResumeButton->setVisible(!nameFixed || fixedChoice == Choice::Resume);
        mCreateButton->setVisible(!nameFixed || fixedChoice == Choice::Create);
        const MyGUI::IntCoord client = mMainWidget->getClientCoord();
        alignButtonsRight(client.width - WINDOW_PADDING, client.height - WINDOW_PADDING, { mResumeButton, mCreateButton });
        alignButtonsLeft(WINDOW_PADDING, client.height - WINDOW_PADDING, { mCancelButton });

        if (!isVisible())
            setVisible(true);
        MyGUI::LayerManager::getInstance().upLayerItem(mMainWidget);
        focus();
    }

    void CharacterDialog::close()
    {
        mOpen = false;
        mChosen = nullptr;
        mCancelled = nullptr;
        if (isVisible())
            setVisible(false);
    }

    std::string CharacterDialog::getName() const
    {
        return mNameEdit->getOnlyText().asUTF8();
    }

    std::string CharacterDialog::getMessage() const
    {
        return mMessage->getCaption().asUTF8();
    }

    void CharacterDialog::setName(const std::string& name)
    {
        if (!mNameFixed)
            mNameEdit->setCaption(MyGUI::TextIterator::toTagsString(name));
    }

    bool CharacterDialog::getRemember() const
    {
        return mRememberCheck->getVisible() && mRememberCheck->getChecked();
    }

    void CharacterDialog::setRemember(bool remember)
    {
        if (mRememberCheck->getVisible() && mRememberCheck->getChecked() != remember)
            mRememberCheck->toggle();
    }

    void CharacterDialog::setPassword(const std::string& password)
    {
        mPasswordEdit->setCaption(MyGUI::TextIterator::toTagsString(password));
    }

    void CharacterDialog::focus()
    {
        MyGUI::EditBox* edit = mNameFixed || !mNameEdit->getOnlyText().empty() ? mPasswordEdit : mNameEdit;
        MyGUI::InputManager::getInstance().setKeyFocusWidget(edit);
    }

    void CharacterDialog::onOpen()
    {
        WindowModal::onOpen();
        focus();
    }

    void CharacterDialog::finish(bool ok, Choice choice)
    {
        if (!mOpen)
            return;
        const std::string name = mNameEdit->getOnlyText().asUTF8();
        // Read with its MyGUI tags, as the Login/Register boxes hash it: the same password gives the same hash
        const std::string password = mPasswordEdit->getCaption().asUTF8();
        if (ok && (name.empty() || password.empty()))
        {
            focus(); // a name and a password are needed: the window stays
            return;
        }
        Chosen chosen = std::move(mChosen);
        Cancelled cancelled = std::move(mCancelled);
        close();
        // Called last: they may open the window again
        if (ok && chosen)
            chosen(choice, name, password);
        else if (!ok && cancelled)
            cancelled();
    }

    bool CharacterDialog::exit()
    {
        finish(false, Choice::Resume);
        return !mOpen;
    }

    void CharacterDialog::onFrame(float duration)
    {
        WindowModal::onFrame(duration);
        if (mFrameOwner)
            mFrameOwner(duration);
    }

    void CharacterDialog::onResumeClicked(MyGUI::Widget* /*sender*/)
    {
        finish(true, Choice::Resume);
    }

    void CharacterDialog::onCreateClicked(MyGUI::Widget* /*sender*/)
    {
        finish(true, Choice::Create);
    }

    void CharacterDialog::onCancelClicked(MyGUI::Widget* /*sender*/)
    {
        finish(false, Choice::Resume);
    }

    void CharacterDialog::onEditAccepted(MyGUI::EditBox* sender)
    {
        // Enter in the name goes to the password; in the password, the choice kept or Resume
        if (sender == mNameEdit && !mNameFixed)
        {
            MyGUI::InputManager::getInstance().setKeyFocusWidget(mPasswordEdit);
            return;
        }
        finish(true, mNameFixed ? mFixedChoice : Choice::Resume);
    }
}
