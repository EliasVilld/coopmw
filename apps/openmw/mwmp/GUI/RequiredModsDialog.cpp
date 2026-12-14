#include "RequiredModsDialog.hpp"

#include "Localization.hpp"

#include <algorithm>
#include <functional>
#include <optional>
#include <regex>
#include <sstream>

#include <SDL_misc.h>

#include <MyGUI_InputManager.h>
#include <MyGUI_RenderManager.h>
#include <MyGUI_TextIterator.h>
#include <MyGUI_Window.h>

#include <components/misc/strings/lower.hpp>
#include <components/openmw-mp/TimedLog.hpp>

#include "../ClientSettings.hpp"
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

        Tes3mpRowList::Cell textCell(const std::string& text)
        {
            Tes3mpRowList::Cell cell{ text.empty() ? "-" : text };
            cell.unknown = text.empty();
            return cell;
        }
    }

    void setModLinkOpener(std::function<void(const std::string&)> opener)
    {
        sLinkOpener = std::move(opener);
    }

    void setModRows(Tes3mpRowList& list, const std::vector<ModRow>& rows, bool problems)
    {
        // the problem (file names) takes the room left when shown, else the mod's name
        std::vector<Tes3mpRowList::Column> columns = { { "name", "ModsColumnName", problems ? 170 : 0 } };
        if (!problems)
            columns.push_back({ "type", "DataFilesColumnType", 130 }); // "ESM + ESP + Lua"
        columns.push_back({ "version", "ModsColumnVersion", 140 }); // room for a checksum ("CRC 7B6AF5B9")
        if (problems)
            columns.push_back({ "problem", "ModsColumnProblem", 0 });
        columns.push_back({ "link", "ModsColumnLink", 70, MyGUI::Align::Left, true, false });
        if (list.getColumns().size() != columns.size() || list.getColumns()[1].key != columns[1].key)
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
            if (!problems)
                row.cells.push_back(textCell(rows[i].type));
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
        std::string shownFile(const DataFileRow& row)
        {
            return row.file.substr(0, row.file.rfind('.'));
        }

        std::string shownType(const DataFileRow& row)
        {
            std::vector<std::string> files = row.otherFiles;
            files.push_back(row.file);
            return contentFileTypes(files);
        }

        std::optional<MyGUI::Colour> toneColour(RowTone tone)
        {
            switch (tone)
            {
                case RowTone::Moved:
                    return MyGUI::Colour(0.45f, 0.68f, 0.95f);
                case RowTone::Enabled:
                    return MyGUI::Colour(0.45f, 0.80f, 0.38f);
                case RowTone::Download:
                    return MyGUI::Colour(0.95f, 0.55f, 0.15f);
                case RowTone::Problem:
                    return MyGUI::Colour(0.90f, 0.30f, 0.25f); // the red of an incompatible server
                case RowTone::Disabled:
                    return MyGUI::Colour(0.55f, 0.55f, 0.55f);
                case RowTone::Plain:
                    break;
            }
            return std::nullopt;
        }

        const int VISIBLE_FILE_ROWS = 15; // the others scroll
        const int MIN_MOD_WIDTH = 180;
        const int MAX_FILE_WIDTH = 260;

        // Width of a column that shows its header and each of its texts whole
        template <class Text>
        int columnWidth(
            const Tes3mpRowList& list, const std::string& header, const std::vector<DataFileRow>& rows, Text text)
        {
            int width = list.measureText(tr(header)) + 20; // room for the sort arrow
            for (const DataFileRow& row : rows)
                width = std::max(width, list.measureText(std::invoke(text, row)) + 8);
            return width;
        }

        std::vector<Tes3mpRowList::Column> dataFileColumns(const Tes3mpRowList& list,
            const std::vector<DataFileRow>& rows, const std::string& stateHeader, bool actions)
        {
            const int placeWidth
                = std::max(list.measureText(tr("DataFilesColumnPlace")) + 20, list.measureText("888") + 8);
            const int fileWidth
                = std::min(MAX_FILE_WIDTH, columnWidth(list, "DataFilesColumnFile", rows, shownFile));
            const int linkWidth = std::max(
                list.measureText(tr("ModsColumnLink")) + 8, list.measureText(tr("ModsLinkButton")) + 24);
            std::vector<Tes3mpRowList::Column> columns{
                { "place", "DataFilesColumnPlace", placeWidth, MyGUI::Align::Right },
                { "file", "DataFilesColumnFile", fileWidth },
                { "type", "DataFilesColumnType", columnWidth(list, "DataFilesColumnType", rows, shownType) },
                { "mod", "ModsColumnName", 0 },
                { "state", stateHeader, columnWidth(list, stateHeader, rows, &DataFileRow::state) },
            };
            if (actions)
                columns.push_back({ "action", "DataFilesColumnAction",
                    columnWidth(list, "DataFilesColumnAction", rows, &DataFileRow::action) });
            columns.push_back({ "link", "ModsColumnLink", linkWidth, MyGUI::Align::Left, true, false });
            return columns;
        }

        std::vector<Tes3mpRowList::Cell> dataFileCells(const DataFileRow& row, bool actions)
        {
            Tes3mpRowList::Cell place = textCell(row.place > 0 ? std::to_string(row.place) : std::string());
            if (row.place > 0)
                place.sortNumber = static_cast<double>(row.place);
            Tes3mpRowList::Cell file{ shownFile(row) };
            file.toolTip = row.file;
            for (const std::string& other : row.otherFiles)
                file.toolTip += "\n" + other;
            std::vector<Tes3mpRowList::Cell> cells{ place, file, textCell(shownType(row)), textCell(row.mod),
                { row.state } };
            if (actions)
                cells.push_back(textCell(row.action));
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

    int setDataFileRows(Tes3mpRowList& list, const std::vector<DataFileRow>& rows, const std::string& stateHeader,
        bool differencesOnly)
    {
        const bool actions
            = std::any_of(rows.begin(), rows.end(), [](const DataFileRow& row) { return !row.action.empty(); });
        list.setDefaultSort("place", true);
        list.setColumns(dataFileColumns(list, rows, stateHeader, actions));

        std::vector<Tes3mpRowList::Row> shown;
        for (size_t i = 0; i < rows.size(); ++i)
        {
            if (differencesOnly && !rows[i].problem && !rows[i].change)
                continue;
            Tes3mpRowList::Row row;
            row.key = rowKey(i);
            row.cells = dataFileCells(rows[i], actions);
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

    namespace
    {
        // in the client's settings: "nexusmods.com,moddb.com"
        const char* LINK_SITES_CATEGORY = "General";
        const char* LINK_SITES_KEY = "linkSitesRemembered";

        std::vector<std::string> rememberedLinkSites()
        {
            std::vector<std::string> sites;
            std::stringstream list(ClientSettings::getString(LINK_SITES_CATEGORY, LINK_SITES_KEY));
            for (std::string site; std::getline(list, site, ',');)
                if (!site.empty())
                    sites.push_back(site);
            return sites;
        }

        void rememberLinkSite(const std::string& site)
        {
            std::vector<std::string> sites = rememberedLinkSites();
            if (std::find(sites.begin(), sites.end(), site) != sites.end())
                return;
            sites.push_back(site);
            std::string list;
            for (const std::string& known : sites)
                list += (list.empty() ? "" : ",") + known;
            ClientSettings::setString(LINK_SITES_CATEGORY, LINK_SITES_KEY, list);
            ClientSettings::save();
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Required mods: links of %s open without asking", site.c_str());
        }

        void openModLink(const std::string& link)
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Required mods: opening link %s", link.c_str());
            if (sLinkOpener)
                sLinkOpener(link);
            else if (SDL_OpenURL(link.c_str()) != 0)
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Required mods: the link could not be opened: %s", SDL_GetError());
        }
    }

    std::string linkSite(const std::string& link)
    {
        static const std::regex address(R"(^https?://([^/:?#@]+))", std::regex::icase);
        std::smatch match;
        if (!std::regex_search(link, match, address))
            return std::string();
        std::string host = Misc::StringUtils::lowerCase(match[1].str());
        if (host.rfind("www.", 0) == 0)
            host.erase(0, 4);
        return host;
    }

    bool isLinkSiteRemembered(const std::string& site)
    {
        const std::vector<std::string> sites = rememberedLinkSites();
        return !site.empty() && std::find(sites.begin(), sites.end(), site) != sites.end();
    }

    std::size_t rememberedLinkSiteCount()
    {
        return rememberedLinkSites().size();
    }

    bool forgetLinkSites()
    {
        ClientSettings::setString(LINK_SITES_CATEGORY, LINK_SITES_KEY, std::string());
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Required mods: remembered link sites forgotten");
        return ClientSettings::save();
    }

    void confirmModLink(PromptDialog& confirm, const std::string& link)
    {
        const std::string site = linkSite(link);
        if (isLinkSiteRemembered(site))
        {
            openModLink(link);
            return;
        }
        PromptDialog::Options options;
        options.title = tr("RequiredModsOpenLink");
        options.message = tr("RequiredModsOpenLinkMessage", { { "link", link } });
        options.cancel = true;
        if (!site.empty())
            options.check = tr("RequiredModsRememberSite", { { "site", site } });
        confirm.open(options,
            [link, site, &confirm](const std::string&)
            {
                if (!site.empty() && confirm.getChecked())
                    rememberLinkSite(site);
                openModLink(link);
            },
            []() {});
    }

    RequiredModsDialog::RequiredModsDialog()
        : WindowModal("tes3mp_required_mods.layout")
    {
        getWidget(mMessage, "Message");
        getWidget(mList, "ModList");
        getWidget(mCloseButton, "CloseButton");
        getWidget(mActionButton, "ActionButton");
        getWidget(mDifferencesCheck, "DifferencesCheck");
        mLayoutSize = mMainWidget->getSize();
        mCloseButton->eventMouseButtonClick += MyGUI::newDelegate(this, &RequiredModsDialog::onCloseClicked);
        mActionButton->eventMouseButtonClick += MyGUI::newDelegate(this, &RequiredModsDialog::onActionClicked);
        mActionButton->setVisible(false);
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
        setAction(std::string(), false, nullptr);
        setCloseCaption(tr("Close"));
        mMainWidget->setSize(mLayoutSize);
        mDifferencesCheck->setVisible(false);
        setModRows(*mList, mRows, true);
        if (!mRows.empty())
            mList->setSelectedKey(rowKey(0));
        show(title, message, std::move(closed));
    }

    void RequiredModsDialog::openDataFiles(const std::string& title, const std::string& message,
        std::vector<DataFileRow> rows, std::function<void()> closed, const std::string& stateHeader)
    {
        mFileRows = std::move(rows);
        mStateHeader = stateHeader;
        mRows.clear();
        mDifferencesCheck->setVisible(true);
        setAction(std::string(), false, nullptr);
        setCloseCaption(tr("Close"));
        fitToFiles(setDataFileRows(*mList, mFileRows, mStateHeader, mDifferencesCheck->getChecked()));
        // nothing selected: the highlight would hide the colours of the rows
        mList->setSelectedKey(std::string());
        show(title, message, std::move(closed));
    }

    void RequiredModsDialog::updateRows(const std::string& message, std::vector<Row> rows)
    {
        mRows = std::move(rows);
        setModRows(*mList, mRows, true);
        setMessage(message);
    }

    void RequiredModsDialog::updateDataFiles(const std::string& message, std::vector<DataFileRow> rows)
    {
        mFileRows = std::move(rows);
        setDataFileRows(*mList, mFileRows, mStateHeader, mDifferencesCheck->getChecked());
        setMessage(message);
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
        mAction = nullptr;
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
        setDataFileRows(*mList, mFileRows, mStateHeader, checked);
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
        std::vector<MyGUI::Widget*> buttons;
        if (mActionButton->getVisible())
            buttons.push_back(mActionButton);
        buttons.push_back(mCloseButton);
        alignButtonsRight(client.width - WINDOW_PADDING, client.height - WINDOW_PADDING, buttons);
        mDifferencesCheck->setPosition(WINDOW_PADDING,
            mCloseButton->getTop() + (mCloseButton->getHeight() - mDifferencesCheck->getHeight()) / 2);
    }

    void RequiredModsDialog::setAction(const std::string& caption, bool enabled, std::function<void()> clicked)
    {
        mAction = std::move(clicked);
        mActionButton->setCaption(MyGUI::TextIterator::toTagsString(caption));
        mActionButton->setVisible(!caption.empty());
        setActionEnabled(enabled);
        placeButtons();
    }

    void RequiredModsDialog::setActionEnabled(bool enabled)
    {
        mActionButton->setEnabled(enabled);
        mActionButton->setAlpha(enabled ? 1.f : 0.5f); // the button skin looks the same when disabled
    }

    void RequiredModsDialog::setCloseCaption(const std::string& caption)
    {
        mCloseButton->setCaption(MyGUI::TextIterator::toTagsString(caption));
        placeButtons();
    }

    void RequiredModsDialog::setMessage(const std::string& message)
    {
        mMessageText = message;
        mMessage->setCaption(MyGUI::TextIterator::toTagsString(message));
    }

    bool RequiredModsDialog::clickAction()
    {
        if (!mOpen || !mActionButton->getVisible() || !mActionButton->getEnabled())
            return false;
        onActionClicked(mActionButton);
        return true;
    }

    std::string RequiredModsDialog::getActionCaption() const
    {
        return mActionButton->getVisible() ? mActionButton->getCaption().asUTF8() : std::string();
    }

    bool RequiredModsDialog::isActionEnabled() const
    {
        return mActionButton->getVisible() && mActionButton->getEnabled();
    }

    void RequiredModsDialog::onActionClicked(MyGUI::Widget* /*sender*/)
    {
        if (mOpen && mAction && mActionButton->getEnabled())
        {
            const std::function<void()> action = mAction; // a copy: the call may replace mAction
            action();
        }
    }
}
