#include "CharacterDialog.hpp"

#include "Localization.hpp"

#include <algorithm>
#include <string_view>

#include <MyGUI_InputManager.h>
#include <MyGUI_LayerManager.h>

#include "../CharacterRegistry.hpp"
#include "Widgets.hpp"

namespace mwmp::gui
{
    namespace
    {
        // shown in the password box for a kept password: never the password itself (only its hash is kept)
        constexpr std::string_view sKeptMask = "********";
        constexpr int sListClientWidth = 560; // the window over the list: room for its columns
        constexpr const char* sKeptIcon = "textures/tes3mp/lock.png";
    }

    CharacterDialog::CharacterDialog()
        : WindowModal("tes3mp_character.layout")
    {
        getWidget(mMessage, "Message");
        getWidget(mNameLabel, "NameLabel");
        getWidget(mPasswordLabel, "PasswordLabel");
        getWidget(mList, "CharacterList");
        getWidget(mNameEdit, "NameEdit");
        getWidget(mPasswordEdit, "PasswordEdit");
        getWidget(mRememberCheck, "RememberCheck");
        getWidget(mResumeButton, "ResumeButton");
        getWidget(mCreateButton, "CreateButton");
        getWidget(mNewButton, "NewButton");
        getWidget(mOtherButton, "OtherButton");
        getWidget(mCancelButton, "CancelButton");

        mPasswordEdit->setEditPassword(true);
        mRememberCheck->setVisible(CharacterRegistry::canKeepPasswords());
        setTextToolTip(mRememberCheck, tr("CharacterRememberTip"));
        mResumeButton->eventMouseButtonClick += MyGUI::newDelegate(this, &CharacterDialog::onResumeClicked);
        mCreateButton->eventMouseButtonClick += MyGUI::newDelegate(this, &CharacterDialog::onCreateClicked);
        mCancelButton->eventMouseButtonClick += MyGUI::newDelegate(this, &CharacterDialog::onCancelClicked);
        mNewButton->eventMouseButtonClick += MyGUI::newDelegate(this, &CharacterDialog::onNewClicked);
        mOtherButton->eventMouseButtonClick += MyGUI::newDelegate(this, &CharacterDialog::onOtherClicked);
        mNameEdit->eventEditSelectAccept += MyGUI::newDelegate(this, &CharacterDialog::onEditAccepted);
        mPasswordEdit->eventEditSelectAccept += MyGUI::newDelegate(this, &CharacterDialog::onEditAccepted);
        mPasswordEdit->eventEditTextChange += MyGUI::newDelegate(this, &CharacterDialog::onPasswordChanged);
        mList->setDefaultSort("time", false); // the last played first
        mList->setColumns({
            // the character's name takes the room left
            { "name", "MyCharactersColumnName", 0 },
            { "level", "CharacterColumnLevel", 76, MyGUI::Align::Right, false },
            { "class", "CharacterColumnClass", 120 },
            { "time", "MyCharactersColumnTime", 160, MyGUI::Align::Left, false },
        });
        mList->eventSelectionChanged += MyGUI::newDelegate(this, &CharacterDialog::onListSelected);
        mList->eventRowActivated += MyGUI::newDelegate(this, &CharacterDialog::onListAccepted);
        mBaseClientWidth = mMainWidget->getClientCoord().width;
        mListMode = false;
        layout();
    }

    void CharacterDialog::open(const std::string& title, const std::string& message, const std::string& name,
        bool nameFixed, Choice fixedChoice, Chosen chosen, Cancelled cancelled, bool singleChoice)
    {
        mChosen = std::move(chosen);
        mCancelled = std::move(cancelled);
        mFixedChoice = fixedChoice;
        mOpen = true;
        mKnown.clear();
        mFromList = false;

        setTitle(title);
        mMessage->setCaption(MyGUI::TextIterator::toTagsString(message));
        mNameEdit->setCaption(MyGUI::TextIterator::toTagsString(name));
        if (!nameFixed)
            mRememberCheck->setChecked(false);
        // Asked again: one button goes on with the choice made, the other is hidden
        const bool both = !nameFixed && !singleChoice;
        showFields(nameFixed, both || fixedChoice == Choice::Resume, both || fixedChoice == Choice::Create);

        if (!isVisible())
            setVisible(true);
        MyGUI::LayerManager::getInstance().upLayerItem(mMainWidget);
        focus();
    }

    void CharacterDialog::openList(const std::string& title, const std::string& message, const std::vector<Known>& known,
        Chosen chosen, Cancelled cancelled)
    {
        if (known.empty())
        {
            open(title, message, "", false, Choice::Resume, std::move(chosen), std::move(cancelled));
            return;
        }
        mChosen = std::move(chosen);
        mCancelled = std::move(cancelled);
        mFixedChoice = Choice::Resume;
        mOpen = true;
        mKnown = known;
        mFromList = false;
        mListMessage = message;

        setTitle(title);
        // as My characters shows them: one row per character, keyed by its account
        std::vector<Tes3mpRowList::Row> rows;
        for (const Known& character : mKnown)
        {
            Tes3mpRowList::Row row;
            row.key = character.account;
            const std::string shown = character.name.empty() || character.name == character.account
                ? character.account
                : character.name + " (" + character.account + ")";
            Tes3mpRowList::Cell name{ shown };
            name.toolTip = character.cell.empty() ? shown : shown + "\n" + character.cell;
            if (character.kept)
            {
                // its kept password: an icon before the name, as the favourite star of the server browser
                name.icon = sKeptIcon;
                name.toolTip += "\n" + tr("CharacterPasswordKept");
            }
            row.cells.push_back(name);
            Tes3mpRowList::Cell level{ character.level > 0 ? std::to_string(character.level) : std::string() };
            if (character.level > 0)
                level.sortNumber = character.level;
            else
                level.unknown = true;
            row.cells.push_back(level);
            Tes3mpRowList::Cell className{ character.className };
            className.toolTip = character.className;
            className.unknown = character.className.empty();
            row.cells.push_back(className);
            Tes3mpRowList::Cell time{ localDateTime(character.time) };
            time.sortNumber = static_cast<double>(character.time);
            row.cells.push_back(time);
            rows.push_back(std::move(row));
        }
        mList->setRows(std::move(rows));
        mList->setSelectedKey(mList->getRow(0).key); // the first shown: the last played
        showList();

        if (!isVisible())
            setVisible(true);
        MyGUI::LayerManager::getInstance().upLayerItem(mMainWidget);
        focus();
    }

    void CharacterDialog::showFields(bool nameFixed, bool resume, bool create)
    {
        mListMode = false;
        mNameFixed = nameFixed;
        mPrefilled = false;
        mNameEdit->setEditReadOnly(nameFixed);
        mPasswordEdit->setCaption("");
        mResumeButton->setCaption(tr("CharacterResume"));
        mResumeButton->setVisible(resume);
        mCreateButton->setVisible(create);
        layout();
    }

    void CharacterDialog::showList()
    {
        mListMode = true;
        mNameFixed = false;
        mFromList = false;
        mMessage->setCaption(MyGUI::TextIterator::toTagsString(mListMessage));
        mResumeButton->setCaption(tr("CharacterPlay"));
        mResumeButton->setVisible(true);
        mCreateButton->setVisible(false);
        choose(mList->getSelectedKey()); // the one chosen before New character or Other character...
        layout();
    }

    const CharacterDialog::Known* CharacterDialog::chosen() const
    {
        for (const Known& character : mKnown)
            if (character.account == mList->getSelectedKey())
                return &character;
        return nullptr;
    }

    void CharacterDialog::choose(const std::string& account)
    {
        mList->setSelectedKey(account);
        if (chosen() == nullptr && mList->getRowCount() > 0)
            mList->setSelectedKey(mList->getRow(0).key);
        // its kept password stands in the box (masked); typing replaces it
        const Known* character = chosen();
        mPrefilled = character != nullptr && character->kept;
        mPasswordEdit->setCaption(mPrefilled ? std::string(sKeptMask) : std::string());
        mRememberCheck->setChecked(mPrefilled);
    }

    void CharacterDialog::layout()
    {
        // the buttons: Cancel on the left, the choices on the right; the window widens when they need more room, and
        // for the columns of the list
        mNewButton->setVisible(mListMode);
        mOtherButton->setVisible(mListMode);
        std::vector<MyGUI::Widget*> right;
        for (MyGUI::Widget* button : { static_cast<MyGUI::Widget*>(mOtherButton), static_cast<MyGUI::Widget*>(mNewButton),
                 static_cast<MyGUI::Widget*>(mCreateButton), static_cast<MyGUI::Widget*>(mResumeButton) })
            if (button->getVisible())
                right.push_back(button);
        int needed = 2 * WINDOW_PADDING + mCancelButton->getWidth();
        for (MyGUI::Widget* button : right)
            needed += WIDGET_SPACING + button->getWidth();
        const MyGUI::IntCoord client = mMainWidget->getClientCoord();
        const int frameWidth = mMainWidget->getWidth() - client.width;
        const int frameHeight = mMainWidget->getHeight() - client.height;
        const int clientWidth = std::max({ needed, mBaseClientWidth, mListMode ? sListClientWidth : 0 });
        const int width = clientWidth - 2 * WINDOW_PADDING;
        mMainWidget->setSize(clientWidth + frameWidth, mMainWidget->getHeight()); // the boxes stretch with it

        // rows from the top, 8 px apart: the message (wrapped again at this width, as tall as its lines), then the
        // list or the name, the password, the remember box
        const MyGUI::UString message = mMessage->getCaption();
        mMessage->setCaption("");
        mMessage->setCaption(message);
        mMessage->setSize(mMessage->getWidth(), std::max(mMessage->getTextSize().height, defaultFontHeight()) + 4);
        int y = mMessage->getBottom() + WIDGET_SPACING;
        mList->setVisible(mListMode);
        mNameLabel->setVisible(!mListMode);
        mNameEdit->setVisible(!mListMode);
        if (mListMode)
        {
            mList->setCoord(WINDOW_PADDING, y, width, mList->getHeight()); // its height: the layout's (rows scroll)
            y = mList->getBottom() + WIDGET_SPACING;
        }
        else
        {
            mNameLabel->setPosition(mNameLabel->getLeft(), y);
            mNameEdit->setPosition(mNameEdit->getLeft(), y);
            y = mNameEdit->getBottom() + WIDGET_SPACING;
        }
        mPasswordLabel->setPosition(mPasswordLabel->getLeft(), y);
        mPasswordEdit->setPosition(mPasswordEdit->getLeft(), y);
        y = mPasswordEdit->getBottom() + WIDGET_SPACING;
        mRememberCheck->setPosition(mRememberCheck->getLeft(), y);
        const int rowsBottom = mRememberCheck->getVisible() ? mRememberCheck->getBottom() : mPasswordEdit->getBottom();

        const int clientHeight = rowsBottom + WIDGET_SPACING + mResumeButton->getHeight() + WINDOW_PADDING;
        mMainWidget->setSize(clientWidth + frameWidth, clientHeight + frameHeight);
        alignButtonsRight(clientWidth - WINDOW_PADDING, clientHeight - WINDOW_PADDING, right);
        alignButtonsLeft(WINDOW_PADDING, clientHeight - WINDOW_PADDING, { mCancelButton });
        center();
    }

    bool CharacterDialog::isChoiceShown(Choice choice) const
    {
        if (mListMode && choice == Choice::Create)
            return mNewButton->getVisible();
        return (choice == Choice::Resume ? mResumeButton : mCreateButton)->getVisible();
    }

    std::string CharacterDialog::describeList() const
    {
        if (!mListMode)
            return "list=none" + std::string(mFromList ? " fromlist=1" : "");
        // the rows as shown (sorted), their cells and those cut with "..."
        std::string accounts;
        std::string rows;
        std::string cut;
        for (size_t r = 0; r < mList->getRowCount(); ++r)
        {
            const Tes3mpRowList::Row& row = mList->getRow(r);
            accounts += (r ? "," : "") + row.key;
            rows += r ? "|" : "";
            for (size_t c = 0; c < row.cells.size(); ++c)
            {
                rows += (c ? "/" : "") + row.cells[c].text;
                if (mList->isCellCut(r, c))
                    cut += (cut.empty() ? "" : ",") + std::to_string(r) + ":" + std::to_string(c);
            }
            rows += row.cells.empty() || row.cells[0].icon.empty() ? "/" : "/Kept"; // the kept password's icon
        }
        return "list=\"" + accounts + "\" selected=\"" + mList->getSelectedKey() + "\" kept=" + (mPrefilled ? "1" : "0")
            + " buttons=" + (mResumeButton->getVisible() ? "play" : "") + (mNewButton->getVisible() ? "+new" : "")
            + (mOtherButton->getVisible() ? "+other" : "") + " headers=\"" + mList->describeHeaders() + "\" rows=\""
            + rows + "\" cut=\"" + cut + "\"";
    }

    bool CharacterDialog::select(const std::string& account)
    {
        for (const Known& character : mKnown)
            if (mListMode && character.account == account)
            {
                choose(account);
                return true;
            }
        return false;
    }

    bool CharacterDialog::sortBy(const std::string& column)
    {
        return mListMode && mList->clickHeader(column);
    }

    bool CharacterDialog::pressNew()
    {
        if (!mListMode || !mNewButton->getVisible())
            return false;
        onNewClicked(mNewButton);
        return true;
    }

    bool CharacterDialog::pressOther()
    {
        if (!mListMode || !mOtherButton->getVisible())
            return false;
        onOtherClicked(mOtherButton);
        return true;
    }

    void CharacterDialog::close()
    {
        mOpen = false;
        mFromList = false;
        mChosen = nullptr;
        mCancelled = nullptr;
        if (isVisible())
            setVisible(false);
    }

    std::string CharacterDialog::getName() const
    {
        if (mListMode)
        {
            const Known* character = chosen();
            return character != nullptr ? character->account : std::string();
        }
        return mNameEdit->getOnlyText().asUTF8();
    }

    std::string CharacterDialog::getMessage() const
    {
        return mMessage->getCaption().asUTF8();
    }

    void CharacterDialog::setName(const std::string& name)
    {
        // over the list: that character chosen, or the name typed as with Other character...
        if (mListMode && select(name))
            return;
        if (mListMode)
        {
            mFromList = true;
            showFields(false, true, true);
        }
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
        mPrefilled = false;
        mPasswordEdit->setCaption(MyGUI::TextIterator::toTagsString(password));
    }

    void CharacterDialog::focus()
    {
        MyGUI::EditBox* edit = mListMode || mNameFixed || !mNameEdit->getOnlyText().empty() ? mPasswordEdit : mNameEdit;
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
        if (!ok && mFromList)
        {
            showList(); // Cancel of New character or Other character...: back to the list
            focus();
            return;
        }
        const std::string name = getName();
        // Read with its MyGUI tags, as the Login/Register boxes hash it: the same password gives the same hash
        const bool kept = mListMode && mPrefilled;
        const std::string password = kept ? std::string() : mPasswordEdit->getCaption().asUTF8();
        if (ok && (name.empty() || (password.empty() && !kept)))
        {
            focus(); // a name and a password are needed: the window stays
            return;
        }
        mUsedKept = ok && kept;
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

    void CharacterDialog::onPasswordChanged(MyGUI::EditBox* /*sender*/)
    {
        if (!mPrefilled)
            return;
        // typing over the kept password: what is typed now, without the mask before it
        mPrefilled = false;
        std::string typed = mPasswordEdit->getCaption().asUTF8();
        if (typed.size() >= sKeptMask.size() && typed.compare(0, sKeptMask.size(), sKeptMask) == 0)
            typed.erase(0, sKeptMask.size());
        else if (typed.size() < sKeptMask.size())
            typed.clear(); // erased
        mPasswordEdit->setCaption(typed);
        mPasswordEdit->setTextCursor(mPasswordEdit->getTextLength());
    }

    void CharacterDialog::onListSelected(Tes3mpRowList* /*sender*/, const std::string& key)
    {
        choose(key);
        focus();
    }

    void CharacterDialog::onListAccepted(Tes3mpRowList* /*sender*/, const std::string& key)
    {
        choose(key);
        finish(true, Choice::Resume);
    }

    void CharacterDialog::onNewClicked(MyGUI::Widget* /*sender*/)
    {
        // a character to create: name and password typed, Create only
        mMessage->setCaption(MyGUI::TextIterator::toTagsString(tr("CharacterNewMessage")));
        mNameEdit->setCaption("");
        mRememberCheck->setChecked(false);
        showFields(false, false, true);
        mFromList = true;
        focus();
    }

    void CharacterDialog::onOtherClicked(MyGUI::Widget* /*sender*/)
    {
        // a character this computer does not know (made on another one): name and password typed, Resume only
        mMessage->setCaption(MyGUI::TextIterator::toTagsString(tr("CharacterOtherMessage")));
        mNameEdit->setCaption("");
        mRememberCheck->setChecked(false);
        showFields(false, true, false);
        mFromList = true;
        focus();
    }

    void CharacterDialog::onEditAccepted(MyGUI::EditBox* sender)
    {
        // Enter in the name goes to the password; in the password, the choice kept or Resume
        if (sender == mNameEdit && !mNameFixed)
        {
            MyGUI::InputManager::getInstance().setKeyFocusWidget(mPasswordEdit);
            return;
        }
        // from New character, Create (the only choice shown)
        const bool createOnly = !mListMode && mCreateButton->getVisible() && !mResumeButton->getVisible();
        finish(true, mNameFixed ? mFixedChoice : (createOnly ? Choice::Create : Choice::Resume));
    }
}
