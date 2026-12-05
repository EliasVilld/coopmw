#include "RequiredModsDialog.hpp"

#include <SDL_misc.h>

#include <MyGUI_InputManager.h>
#include <MyGUI_TextIterator.h>
#include <MyGUI_Window.h>

#include <components/openmw-mp/TimedLog.hpp>

#include "PromptDialog.hpp"
#include "Widgets.hpp"

namespace mwmp::gui
{
    namespace
    {
        std::function<void(const std::string&)> sLinkOpener;
    }

    RequiredModsDialog::RequiredModsDialog()
        : WindowModal("tes3mp_required_mods.layout")
    {
        getWidget(mMessage, "Message");
        getWidget(mList, "ModList");
        getWidget(mOpenLinkButton, "OpenLinkButton");
        getWidget(mCloseButton, "CloseButton");
        mOpenLinkButton->eventMouseButtonClick += MyGUI::newDelegate(this, &RequiredModsDialog::onOpenLinkClicked);
        mCloseButton->eventMouseButtonClick += MyGUI::newDelegate(this, &RequiredModsDialog::onCloseClicked);
        const MyGUI::IntCoord client = mMainWidget->getClientCoord();
        alignButtonsRight(client.width - WINDOW_PADDING, client.height - WINDOW_PADDING, { mCloseButton, mOpenLinkButton });
        // the list reaches WIDGET_SPACING above the buttons (their height follows the font)
        mList->setSize(mList->getWidth(), mCloseButton->getTop() - WIDGET_SPACING - mList->getTop());
        mList->eventListChangePosition += MyGUI::newDelegate(this, &RequiredModsDialog::onRowSelected);
        mList->eventListSelectAccept += MyGUI::newDelegate(this, &RequiredModsDialog::onRowSelected);
        mConfirm = std::make_unique<PromptDialog>();
        mConfirm->setFrameOwner([this](float dt) { onFrame(dt); });
    }

    RequiredModsDialog::~RequiredModsDialog() = default;

    void RequiredModsDialog::setLinkOpener(std::function<void(const std::string&)> opener)
    {
        sLinkOpener = std::move(opener);
    }

    void RequiredModsDialog::open(
        const std::string& title, const std::string& message, std::vector<Row> rows, std::function<void()> closed)
    {
        mRows = std::move(rows);
        mClosed = std::move(closed);
        mOpen = true;
        if (mMainWidget->castType<MyGUI::Window>(false) != nullptr)
            setTitle(title);
        mMessage->setCaption(MyGUI::TextIterator::toTagsString(message));
        mList->removeAllItems();
        for (const Row& row : mRows)
            mList->addItem(MyGUI::TextIterator::toTagsString(row.text + (row.link.empty() ? "" : "  (link)")));
        // the first row with a link is selected: Enter or "Open link" goes to it at once
        for (size_t i = 0; i < mRows.size(); ++i)
            if (!mRows[i].link.empty())
            {
                mList->setIndexSelected(i);
                break;
            }
        updateButtons();
        if (!isVisible())
            setVisible(true);
        center();
        MyGUI::InputManager::getInstance().setKeyFocusWidget(mList);
    }

    void RequiredModsDialog::close()
    {
        mOpen = false;
        mClosed = nullptr;
        mConfirm->close();
        if (isVisible())
            setVisible(false);
    }

    void RequiredModsDialog::finish()
    {
        if (!mOpen)
            return;
        std::function<void()> closed = std::move(mClosed);
        close();
        if (closed)
            closed();
    }

    bool RequiredModsDialog::exit()
    {
        finish();
        return true;
    }

    void RequiredModsDialog::onFrame(float duration)
    {
        WindowModal::onFrame(duration);
        if (mFrameOwner)
            mFrameOwner(duration);
    }

    void RequiredModsDialog::updateButtons()
    {
        const size_t index = mList->getIndexSelected();
        const bool link = index != MyGUI::ITEM_NONE && index < mRows.size() && !mRows[index].link.empty();
        mOpenLinkButton->setEnabled(link);
    }

    void RequiredModsDialog::onRowSelected(MyGUI::ListBox* /*sender*/, size_t /*index*/)
    {
        updateButtons();
    }

    bool RequiredModsDialog::clickOpenLink(size_t row)
    {
        if (!mOpen || row >= mRows.size() || mRows[row].link.empty())
            return false;
        mList->setIndexSelected(row);
        updateButtons();
        onOpenLinkClicked(mOpenLinkButton);
        return true;
    }

    void RequiredModsDialog::onOpenLinkClicked(MyGUI::Widget* /*sender*/)
    {
        const size_t index = mList->getIndexSelected();
        if (index == MyGUI::ITEM_NONE || index >= mRows.size() || mRows[index].link.empty())
            return;
        confirmLink(mRows[index].link);
    }

    // The address comes from the server: shown before anything is opened
    void RequiredModsDialog::confirmLink(const std::string& link)
    {
        PromptDialog::Options options;
        options.title = "Open link";
        options.message = "Open this address in your web browser?\n\n" + link;
        options.cancel = true;
        mConfirm->open(options,
            [link](const std::string&)
            {
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Required mods: opening link %s", link.c_str());
                if (sLinkOpener)
                    sLinkOpener(link);
                else if (SDL_OpenURL(link.c_str()) != 0)
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Required mods: the link could not be opened: %s",
                        SDL_GetError());
            },
            []() {});
    }

    void RequiredModsDialog::onCloseClicked(MyGUI::Widget* /*sender*/)
    {
        finish();
    }
}
