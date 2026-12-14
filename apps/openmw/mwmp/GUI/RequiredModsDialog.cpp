#include "RequiredModsDialog.hpp"

#include "Localization.hpp"

#include <algorithm>
#include <optional>

#include <SDL_misc.h>

#include <MyGUI_InputManager.h>
#include <MyGUI_RenderManager.h>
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
        if (list.getColumns().size() != columns.size() || list.getColumns()[0].key != columns[0].key)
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

    namespace
    {
        std::optional<MyGUI::Colour> toneColour(RowTone tone)
        {
            switch (tone)
            {
                case RowTone::Problem:
                    return MyGUI::Colour(0.90f, 0.30f, 0.25f); // the red of an incompatible server
                case RowTone::Plain:
                    break;
            }
            return std::nullopt;
        }

        const int VISIBLE_FILE_ROWS = 15; // the others scroll
        const int MIN_MOD_WIDTH = 180;
        const int MAX_FILE_WIDTH = 260;

        // Width of a column that shows its header and each of its texts whole
        int columnWidth(const Tes3mpRowList& list, const std::string& header, const std::vector<DataFileRow>& rows,
            std::string DataFileRow::*text)
        {
            int width = list.measureText(tr(header)) + 20; // room for the sort arrow
            for (const DataFileRow& row : rows)
                width = std::max(width, list.measureText(row.*text) + 8);
            return width;
        }

        std::vector<Tes3mpRowList::Column> dataFileColumns(const Tes3mpRowList& list,
            const std::vector<DataFileRow>& rows)
        {
            const int placeWidth
                = std::max(list.measureText(tr("DataFilesColumnPlace")) + 20, list.measureText("888") + 8);
            const int fileWidth
                = std::min(MAX_FILE_WIDTH, columnWidth(list, "DataFilesColumnFile", rows, &DataFileRow::file));
            const int linkWidth = std::max(
                list.measureText(tr("ModsColumnLink")) + 8, list.measureText(tr("ModsLinkButton")) + 24);
            return {
                { "place", "DataFilesColumnPlace", placeWidth, MyGUI::Align::Right },
                { "file", "DataFilesColumnFile", fileWidth },
                { "mod", "ModsColumnName", 0 },
                { "state", "DataFilesColumnState",
                    columnWidth(list, "DataFilesColumnState", rows, &DataFileRow::state) },
                { "link", "ModsColumnLink", linkWidth, MyGUI::Align::Left, true, false },
            };
        }

        Tes3mpRowList::Cell textCell(const std::string& text)
        {
            Tes3mpRowList::Cell cell{ text.empty() ? "-" : text };
            cell.unknown = text.empty();
            return cell;
        }

        std::vector<Tes3mpRowList::Cell> dataFileCells(const DataFileRow& row)
        {
            Tes3mpRowList::Cell place = textCell(row.place > 0 ? std::to_string(row.place) : std::string());
            if (row.place > 0)
                place.sortNumber = static_cast<double>(row.place);
            Tes3mpRowList::Cell file{ row.file };
            file.toolTip = row.file;
            std::vector<Tes3mpRowList::Cell> cells{ place, file, textCell(row.mod), { row.state } };
            if (const auto colour = toneColour(row.tone))
                for (Tes3mpRowList::Cell& cell : cells)
                    cell.colour = *colour;
            Tes3mpRowList::Cell link;
            if (!row.link.empty())
            {
                link.button = tr("ModsLinkButton");
                link.toolTip = row.link;
            }
            cells.push_back(link);
            return cells;
        }
    }

    int setDataFileRows(Tes3mpRowList& list, const std::vector<DataFileRow>& rows, bool differencesOnly)
    {
        list.setDefaultSort("place", true);
        list.setColumns(dataFileColumns(list, rows));

        std::vector<Tes3mpRowList::Row> shown;
        for (size_t i = 0; i < rows.size(); ++i)
        {
            if (differencesOnly && !rows[i].problem)
                continue;
            Tes3mpRowList::Row row;
            row.key = rowKey(i);
            row.cells = dataFileCells(rows[i]);
            shown.push_back(std::move(row));
        }
        list.setRows(std::move(shown));
        return std::max(MIN_MOD_WIDTH, columnWidth(list, "ModsColumnName", rows, &DataFileRow::mod));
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
        getWidget(mDifferencesCheck, "DifferencesCheck");
        mLayoutSize = mMainWidget->getSize();
        mCloseButton->eventMouseButtonClick += MyGUI::newDelegate(this, &RequiredModsDialog::onCloseClicked);
        mDifferencesCheck->eventCheckChanged += MyGUI::newDelegate(this, &RequiredModsDialog::onDifferencesChanged);
        placeButtons();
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
        mFileRows.clear();
        mMainWidget->setSize(mLayoutSize);
        mDifferencesCheck->setVisible(false);
        setModRows(*mList, mRows, true);
        if (!mRows.empty())
            mList->setSelectedKey(rowKey(0));
        show(title, message, std::move(closed));
    }

    void RequiredModsDialog::openDataFiles(const std::string& title, const std::string& message,
        std::vector<DataFileRow> rows, std::function<void()> closed)
    {
        mFileRows = std::move(rows);
        mRows.clear();
        mDifferencesCheck->setVisible(true);
        fitToFiles(setDataFileRows(*mList, mFileRows, mDifferencesCheck->getChecked()));
        // nothing selected: the highlight would hide the colours of the rows
        mList->setSelectedKey(std::string());
        show(title, message, std::move(closed));
    }

    void RequiredModsDialog::fitToFiles(int modWidth)
    {
        const MyGUI::IntSize wanted = mList->sizeFor(modWidth, VISIBLE_FILE_ROWS);
        MyGUI::IntSize size = mMainWidget->getSize() + wanted - mList->getSize();
        const MyGUI::IntSize screen = MyGUI::RenderManager::getInstance().getViewSize();
        const int maxWidth = std::min(mMaxSize.width > 0 ? mMaxSize.width : screen.width, screen.width - 16);
        const int maxHeight = std::min(mMaxSize.height > 0 ? mMaxSize.height : screen.height, screen.height - 16);
        size.width = std::clamp(size.width, std::min(mLayoutSize.width, maxWidth), maxWidth);
        size.height = std::clamp(size.height, std::min(mLayoutSize.height, maxHeight), maxHeight);
        mMainWidget->setSize(size);
    }

    void RequiredModsDialog::show(const std::string& title, const std::string& message, std::function<void()> closed)
    {
        mClosed = std::move(closed);
        mOpen = true;
        if (mMainWidget->castType<MyGUI::Window>(false) != nullptr)
            setTitle(title);
        setMessage(message);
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
        std::string link;
        if (index < mFileRows.size())
            link = mFileRows[index].link;
        else if (index < mRows.size())
            link = mRows[index].link;
        if (!link.empty())
            confirmModLink(*mConfirm, link);
    }

    void RequiredModsDialog::onDifferencesChanged(Tes3mpCheckBox* /*sender*/, bool checked)
    {
        setDataFileRows(*mList, mFileRows, checked);
    }

    bool RequiredModsDialog::clickDifferences()
    {
        if (!mOpen || !mDifferencesCheck->getVisible())
            return false;
        mDifferencesCheck->toggle();
        return true;
    }

    void RequiredModsDialog::onCloseClicked(MyGUI::Widget* /*sender*/)
    {
        finish();
    }

    void RequiredModsDialog::placeButtons()
    {
        const MyGUI::IntCoord client = mMainWidget->getClientCoord();
        alignButtonsRight(client.width - WINDOW_PADDING, client.height - WINDOW_PADDING, { mCloseButton });
        mDifferencesCheck->setPosition(WINDOW_PADDING,
            mCloseButton->getTop() + (mCloseButton->getHeight() - mDifferencesCheck->getHeight()) / 2);
    }

    void RequiredModsDialog::setMessage(const std::string& message)
    {
        mMessageText = message;
        mMessage->setCaption(MyGUI::TextIterator::toTagsString(message));
    }
}
