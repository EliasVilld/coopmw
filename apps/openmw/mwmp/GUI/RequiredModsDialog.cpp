#include "RequiredModsDialog.hpp"

#include "Localization.hpp"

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

        // the row key: its index in the given order
        std::string rowKey(size_t index)
        {
            return std::to_string(index);
        }
    }

    void setModLinkOpener(std::function<void(const std::string&)> opener)
    {
        sLinkOpener = std::move(opener);
    }

    void setModRows(Tes3mpRowList& list, const std::vector<ModRow>& rows, bool problems)
    {
        // the problem (file names) takes the room left when shown, else the mod's name
        std::vector<Tes3mpRowList::Column> columns = { { "name", "ModsColumnName", problems ? 170 : 0 },
            { "version", "ModsColumnVersion", 140 } }; // room for a checksum ("CRC 7B6AF5B9")
        if (problems)
            columns.push_back({ "problem", "ModsColumnProblem", 0 });
        columns.push_back({ "link", "ModsColumnLink", 70, MyGUI::Align::Left, true, false });
        if (list.getColumns().size() != columns.size())
        {
            list.setDefaultSort("name", true); // alphabetical at first
            list.setColumns(columns);
        }

        std::vector<Tes3mpRowList::Row> shown;
        for (size_t i = 0; i < rows.size(); ++i)
        {
            Tes3mpRowList::Row row;
            row.key = rowKey(i);
            row.cells.push_back({ rows[i].name });
            Tes3mpRowList::Cell version{ rows[i].version.empty() ? tr("ModVersionAny") : rows[i].version };
            version.unknown = rows[i].version.empty();
            row.cells.push_back(version);
            if (problems)
                row.cells.push_back({ rows[i].problem });
            Tes3mpRowList::Cell link;
            if (!rows[i].link.empty())
            {
                link.button = tr("ModsLinkButton");
                link.toolTip = rows[i].link;
            }
            row.cells.push_back(link);
            shown.push_back(std::move(row));
        }
        list.setRows(std::move(shown));
    }

    std::string moddedText(std::size_t count)
    {
        return count > 0 ? tr("ModdedYes", { { "count", std::to_string(count) } }) : tr("ModdedNo");
    }

    std::string describeModProblem(const RequiredModProblem& problem)
    {
        return tr(problem.kind == RequiredModProblem::Missing ? "RequiredModMissing" : "RequiredModDifferentVersion",
            { { "file", problem.file } });
    }

    std::string describeRequiredModsRefusal(const RequiredModList& mods, const std::vector<RequiredModProblem>& problems)
    {
        if (problems.empty())
            return std::string();
        std::string text = tr("RequiredModsRefusalList");
        for (const RequiredModProblem& problem : problems)
            text += "\n" + (problem.mod < mods.size() ? mods[problem.mod].name : std::string()) + ": "
                + describeModProblem(problem);
        return text;
    }

    void confirmModLink(PromptDialog& confirm, const std::string& link)
    {
        PromptDialog::Options options;
        options.title = tr("RequiredModsOpenLink");
        options.message = tr("RequiredModsOpenLinkMessage", { { "link", link } });
        options.cancel = true;
        confirm.open(options,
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

    RequiredModsDialog::RequiredModsDialog()
        : WindowModal("tes3mp_required_mods.layout")
    {
        getWidget(mMessage, "Message");
        getWidget(mList, "ModList");
        getWidget(mCloseButton, "CloseButton");
        mCloseButton->eventMouseButtonClick += MyGUI::newDelegate(this, &RequiredModsDialog::onCloseClicked);
        const MyGUI::IntCoord client = mMainWidget->getClientCoord();
        alignButtonsRight(client.width - WINDOW_PADDING, client.height - WINDOW_PADDING, { mCloseButton });
        // the list reaches WIDGET_SPACING above the buttons (their height follows the font)
        mList->setSize(mList->getWidth(), mCloseButton->getTop() - WIDGET_SPACING - mList->getTop());
        mList->eventCellButton += MyGUI::newDelegate(this, &RequiredModsDialog::onLinkClicked);
        setModRows(*mList, {}, true);
        mConfirm = std::make_unique<PromptDialog>();
        mConfirm->setFrameOwner([this](float dt) { onFrame(dt); });
    }

    RequiredModsDialog::~RequiredModsDialog() = default;

    void RequiredModsDialog::open(
        const std::string& title, const std::string& message, std::vector<Row> rows, std::function<void()> closed)
    {
        mRows = std::move(rows);
        mClosed = std::move(closed);
        mOpen = true;
        if (mMainWidget->castType<MyGUI::Window>(false) != nullptr)
            setTitle(title);
        mMessage->setCaption(MyGUI::TextIterator::toTagsString(message));
        setModRows(*mList, mRows, true);
        if (!mRows.empty())
            mList->setSelectedKey(rowKey(0));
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

    bool RequiredModsDialog::clickOpenLink(size_t row)
    {
        return mOpen && mList->clickCellButton(rowKey(row), "link");
    }

    void RequiredModsDialog::onLinkClicked(Tes3mpRowList* /*sender*/, const std::string& key, const std::string& /*column*/)
    {
        const size_t index = static_cast<size_t>(std::atoi(key.c_str()));
        if (index < mRows.size() && !mRows[index].link.empty())
            confirmModLink(*mConfirm, mRows[index].link);
    }

    void RequiredModsDialog::onCloseClicked(MyGUI::Widget* /*sender*/)
    {
        finish();
    }
}
