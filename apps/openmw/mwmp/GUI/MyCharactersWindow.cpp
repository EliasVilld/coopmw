#include "MyCharactersWindow.hpp"

#include "Localization.hpp"

#include <cstdlib>
#include <ctime>
#include <set>
#include <sstream>
#include <thread>

#include <MyGUI_InputManager.h>
#include <MyGUI_LayerManager.h>

#include <components/openmw-mp/TimedLog.hpp>

#include "../GuiController.hpp"
#include "../Main.hpp"
#include "../MasterQuery.hpp"
#include "Widgets.hpp"

namespace mwmp::gui
{
    namespace
    {
        const std::vector<Tes3mpRowList::Column> COLUMNS = {
            // the server's name takes the room left: its default name fits whole in the 760 px window
            { "name", "MyCharactersColumnName", 92 },
            { "account", "MyCharactersColumnAccount", 80 },
            { "server", "MyCharactersColumnServer", 0 },
            { "ping", "MyCharactersColumnPing", 68 },
            { "time", "MyCharactersColumnTime", 136, MyGUI::Align::Left, false },
        };

        std::string dateOf(int64_t time)
        {
            if (time <= 0)
                return std::string();
            const std::time_t value = static_cast<std::time_t>(time);
            std::tm local{};
#ifdef _WIN32
            localtime_s(&local, &value);
#else
            localtime_r(&value, &local);
#endif
            char text[32];
            std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M", &local);
            return text;
        }

        std::string shownName(const KnownCharacter& character)
        {
            return character.name.empty() ? character.account : character.name;
        }

        std::string shownServer(const KnownCharacter& character)
        {
            return character.server.empty() ? character.address : character.server;
        }
    }

    MyCharactersWindow::MyCharactersWindow()
        : WindowModal("tes3mp_my_characters.layout")
    {
        getWidget(mList, "CharacterList");
        getWidget(mEmptyLabel, "EmptyLabel");
        getWidget(mDetails, "Details");
        getWidget(mPlayButton, "PlayButton");
        getWidget(mForgetButton, "ForgetButton");
        getWidget(mNewButton, "NewButton");
        getWidget(mServersButton, "ServersButton");
        getWidget(mBackButton, "BackButton");

        mList->setDefaultSort("time", false); // the last played first
        mList->setColumns(COLUMNS);
        mList->eventSelectionChanged += MyGUI::newDelegate(this, &MyCharactersWindow::onSelectionChanged);
        mList->eventRowActivated += MyGUI::newDelegate(this, &MyCharactersWindow::onRowActivated);
        mPlayButton->eventMouseButtonClick += MyGUI::newDelegate(this, &MyCharactersWindow::onPlayClicked);
        mForgetButton->eventMouseButtonClick += MyGUI::newDelegate(this, &MyCharactersWindow::onForgetClicked);
        mNewButton->eventMouseButtonClick += MyGUI::newDelegate(this, &MyCharactersWindow::onNewClicked);
        mServersButton->eventMouseButtonClick += MyGUI::newDelegate(this, &MyCharactersWindow::onServersClicked);
        mBackButton->eventMouseButtonClick += MyGUI::newDelegate(this, &MyCharactersWindow::onBackClicked);
        layoutButtons();
    }

    void MyCharactersWindow::layoutButtons()
    {
        // right to left from Play, widths following the captions (AutoSizedButton)
        const MyGUI::IntCoord client = mMainWidget->getClientCoord();
        alignButtonsRight(client.width - WINDOW_PADDING, client.height - WINDOW_PADDING,
            { mPlayButton, mForgetButton, mNewButton, mServersButton });
        alignButtonsLeft(WINDOW_PADDING, client.height - WINDOW_PADDING, { mBackButton });
        // the details, then the list, WIDGET_SPACING above the buttons (their height follows the font)
        mDetails->setPosition(mDetails->getLeft(), mPlayButton->getTop() - WIDGET_SPACING - mDetails->getHeight());
        mList->setSize(mList->getWidth(), mDetails->getTop() - WIDGET_SPACING - mList->getTop());
    }

    std::string MyCharactersWindow::keyOf(const KnownCharacter& character)
    {
        return character.account + "@" + character.address;
    }

    void MyCharactersWindow::open()
    {
        mPings.clear();
        populate();
        pingServers();
        if (!mCharacters.empty())
            mList->setSelectedKey(keyOf(mCharacters.front()));
        updateDetails();
        if (!isVisible())
            setVisible(true);
        center();
        MyGUI::LayerManager::getInstance().upLayerItem(mMainWidget);
        MyGUI::InputManager::getInstance().setKeyFocusWidget(mList);
    }

    void MyCharactersWindow::close()
    {
        mPingQuery.reset(); // a ping still running ends alone, its answer dropped
        if (isVisible())
            setVisible(false);
    }

    bool MyCharactersWindow::exit()
    {
        close();
        return true;
    }

    void MyCharactersWindow::onOpen()
    {
        WindowModal::onOpen();
        MyGUI::InputManager::getInstance().setKeyFocusWidget(mList);
    }

    void MyCharactersWindow::onFrame(float duration)
    {
        WindowModal::onFrame(duration);
        if (mPingQuery && mPingQuery->done)
        {
            std::shared_ptr<CharacterServerPings> query = std::move(mPingQuery);
            mPings = query->results;
            populate();
        }
    }

    void MyCharactersWindow::pingServers()
    {
        std::vector<std::pair<std::string, unsigned short>> targets;
        std::set<std::string> seen;
        for (const KnownCharacter& character : mCharacters)
        {
            const std::size_t colon = character.address.rfind(':');
            const int port = colon == std::string::npos ? 0 : std::atoi(character.address.c_str() + colon + 1);
            if (port <= 0 || port > 65535)
            {
                mPings[character.address] = -1;
                continue;
            }
            if (seen.insert(character.address).second)
                targets.emplace_back(character.address.substr(0, colon), static_cast<unsigned short>(port));
        }
        if (targets.empty())
        {
            mPingQuery.reset();
            return;
        }
        // the thread owns a share of the results, never the window
        std::shared_ptr<CharacterServerPings> query = std::make_shared<CharacterServerPings>();
        mPingQuery = query;
        std::thread([query, targets]() {
            query->results = MasterQuery::pingServers(targets);
            query->done = true;
        }).detach();
    }

    void MyCharactersWindow::populate()
    {
        mCharacters = CharacterRegistry::list();
        std::vector<Tes3mpRowList::Row> rows;
        for (const KnownCharacter& character : mCharacters)
        {
            Tes3mpRowList::Row row;
            row.key = keyOf(character);
            Tes3mpRowList::Cell name{ shownName(character) };
            name.toolTip = shownName(character); // whole, when the column cuts it
            row.cells.push_back(name);
            row.cells.push_back({ character.account });
            Tes3mpRowList::Cell server{ shownServer(character) };
            // the whole name (the column may cut it) and the address
            server.toolTip = character.server.empty() ? character.address : character.server + "\n" + character.address;
            row.cells.push_back(server);
            // as in the server browser; not asked yet: "---"
            const auto found = mPings.find(character.address);
            const int ms = found == mPings.end() ? -1 : found->second;
            Tes3mpRowList::Cell ping = pingCell(ms, found != mPings.end() && ms < 0);
            row.cells.push_back(ping);
            Tes3mpRowList::Cell time{ dateOf(character.time) };
            time.sortNumber = static_cast<double>(character.time);
            row.cells.push_back(time);
            rows.push_back(std::move(row));
        }
        const std::string selectedKey = mList->getSelectedKey();
        mList->setRows(std::move(rows));
        mList->setSelectedKey(selectedKey);
        mEmptyLabel->setVisible(mCharacters.empty());
    }

    const KnownCharacter* MyCharactersWindow::selected() const
    {
        if (mList->getSelectedIndex() < 0)
            return nullptr;
        const std::string& key = mList->getSelectedKey();
        for (const KnownCharacter& character : mCharacters)
            if (keyOf(character) == key)
                return &character;
        return nullptr;
    }

    void MyCharactersWindow::updateDetails()
    {
        const KnownCharacter* character = selected();
        mPlayButton->setEnabled(character != nullptr);
        mForgetButton->setEnabled(character != nullptr);
        if (character == nullptr)
        {
            mDetails->setCaption("");
            return;
        }
        std::ostringstream text;
        text << shownName(*character);
        if (character->level > 0)
            text << tr("MyCharactersLevel", { { "level", std::to_string(character->level) } });
        if (!character->className.empty())
            text << " " << character->className;
        if (!character->cell.empty())
            text << tr("MyCharactersCell", { { "cell", character->cell } });
        text << "\n" << shownServer(*character);
        if (!character->server.empty())
            text << " (" << character->address << ")";
        if (!character->keptPassword.empty())
            text << tr("MyCharactersPasswordKept");
        mDetails->setCaption(MyGUI::TextIterator::toTagsString(text.str()));
    }

    bool MyCharactersWindow::select(size_t index)
    {
        if (index >= mList->getRowCount())
            return false;
        mList->setSelectedKey(mList->getRow(index).key);
        updateDetails();
        return true;
    }

    void MyCharactersWindow::onSelectionChanged(Tes3mpRowList* /*sender*/, const std::string& /*key*/)
    {
        updateDetails();
    }

    void MyCharactersWindow::onRowActivated(Tes3mpRowList* /*sender*/, const std::string& /*key*/)
    {
        onPlayClicked(nullptr);
    }

    void MyCharactersWindow::onPlayClicked(MyGUI::Widget* /*sender*/)
    {
        const KnownCharacter* character = selected();
        if (character == nullptr)
            return;
        const KnownCharacter chosen = *character;
        close();
        Main::get().getGuiController()->playCharacter(chosen.address, chosen.account);
    }

    void MyCharactersWindow::onNewClicked(MyGUI::Widget* /*sender*/)
    {
        const KnownCharacter* character = selected();
        const std::string address = character != nullptr ? character->address : std::string();
        close();
        if (address.empty())
            Main::get().getGuiController()->showServerBrowser();
        else
            Main::get().getGuiController()->openCharacterWindow(address, "", "", true);
    }

    void MyCharactersWindow::onForgetClicked(MyGUI::Widget* /*sender*/)
    {
        const KnownCharacter* character = selected();
        if (character == nullptr)
            return;
        CharacterRegistry::forget(character->address, character->account);
        populate();
        if (!mCharacters.empty() && selected() == nullptr)
            mList->setSelectedKey(keyOf(mCharacters.front()));
        updateDetails();
    }

    void MyCharactersWindow::onServersClicked(MyGUI::Widget* /*sender*/)
    {
        close();
        Main::get().getGuiController()->showServerBrowser();
    }

    void MyCharactersWindow::onBackClicked(MyGUI::Widget* /*sender*/)
    {
        close();
    }

    std::string MyCharactersWindow::describe() const
    {
        std::ostringstream out;
        out << "mycharacters visible=" << (isVisible() ? 1 : 0) << " rows=" << mList->getRowCount() << " names=\"";
        for (size_t r = 0; r < mList->getRowCount(); ++r)
            out << (r ? "|" : "") << mList->getRow(r).cells[0].text << "/" << mList->getRow(r).cells[2].text;
        out << "\" pings=\"";
        for (size_t r = 0; r < mList->getRowCount(); ++r)
            out << (r ? "|" : "") << mList->getRow(r).cells[3].text;
        out << "\" servercut=\"";
        for (size_t r = 0; r < mList->getRowCount(); ++r)
            out << (r ? "|" : "") << (mList->isCellCut(r, 2) ? 1 : 0);
        out << "\" pingcut=\"";
        for (size_t r = 0; r < mList->getRowCount(); ++r)
            out << (r ? "|" : "") << (mList->isCellCut(r, 3) ? 1 : 0);
        out << "\" headers=\"" << mList->describeHeaders();
        out << "\" selected=" << mList->getSelectedIndex() << " details=\"";
        std::string details = mDetails->getOnlyText().asUTF8();
        for (char& c : details)
            if (c == '\n')
                c = ' ';
        out << details << "\" play=" << (mPlayButton->getEnabled() ? 1 : 0)
            << " forget=" << (mForgetButton->getEnabled() ? 1 : 0) << " empty=" << (mEmptyLabel->getVisible() ? 1 : 0);
        std::string tip = mList->getSelectedIndex() >= 0
            ? mList->getRow(static_cast<size_t>(mList->getSelectedIndex())).cells[2].toolTip : std::string();
        for (char& c : tip)
            if (c == '\n')
                c = '/';
        out << " servertip=\"" << tip << "\"";
        return out.str();
    }
}
