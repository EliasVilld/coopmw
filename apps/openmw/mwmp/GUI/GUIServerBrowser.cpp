#include "GUIServerBrowser.hpp"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <fstream>
#include <mutex>
#include <numeric>
#include <set>
#include <sstream>

#include <MyGUI_Gui.h>
#include <MyGUI_InputManager.h>
#include <MyGUI_LanguageManager.h>
#include <MyGUI_RenderManager.h>
#include <MyGUI_TextBox.h>

#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/Version.hpp>
#include <components/openmw-mp/VersionCheck.hpp>
#include <components/settings/settings.hpp>

#include "apps/openmw/mwbase/environment.hpp"
#include "apps/openmw/mwbase/windowmanager.hpp"
#include "apps/openmw/mwbase/statemanager.hpp"
#include "apps/openmw/mwgui/mode.hpp"

#include "../Main.hpp"
#include "../GUIController.hpp"
#include "../Networking.hpp"
#include "MasterQuery.hpp"

using namespace mwmp;

static const char* MASTER_SERVER_ADDR = "master.tes3mp.com";
static const unsigned short MASTER_SERVER_PORT = 25561;

static std::string oneLine(std::string text)
{
    std::replace(text.begin(), text.end(), '\n', ' ');
    return text;
}

// T108b: answer of our servers to an unconnected ping:
// "TES3MP|<version>|<protocol>[|<maxPlayers>|<passworded>|<name>]" (the last three since T108b)
struct PingAnswer
{
    std::string version;
    int protocol = -1;
    int maxPlayers = -1;
    int passworded = -1;
    std::string name;
};

static bool parsePingAnswer(const std::string& text, PingAnswer& answer)
{
    if (text.rfind("TES3MP|", 0) != 0)
        return false;
    std::vector<std::string> fields;
    std::size_t start = 7;
    while (fields.size() < 4)
    {
        const std::size_t bar = text.find('|', start);
        fields.push_back(text.substr(start, bar == std::string::npos ? std::string::npos : bar - start));
        if (bar == std::string::npos)
        {
            start = std::string::npos;
            break;
        }
        start = bar + 1;
    }
    if (fields.size() < 2)
        return false;
    answer.version = fields[0];
    answer.protocol = std::atoi(fields[1].c_str());
    if (fields.size() >= 4 && start != std::string::npos)
    {
        answer.maxPlayers = std::atoi(fields[2].c_str());
        answer.passworded = std::atoi(fields[3].c_str());
        answer.name = text.substr(start);
    }
    return true;
}

static bool splitAddress(const std::string& addr, std::string& host, unsigned short& port)
{
    const size_t colon = addr.rfind(':');
    if (colon == std::string::npos || colon == 0)
        return false;
    const int value = std::atoi(addr.c_str() + colon + 1);
    if (value <= 0 || value > 65535)
        return false;
    host = addr.substr(0, colon);
    port = static_cast<unsigned short>(value);
    return true;
}


// N1: colours of the compatibility (version cell of the list, line of the card)
// N1b: local time "HH:MM" of the last list received
static std::string clockText()
{
    const std::time_t now = std::time(nullptr);
    std::tm local {};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char text[8];
    std::strftime(text, sizeof(text), "%H:%M", &local);
    return text;
}

static const MyGUI::Colour COLOUR_COMPATIBLE(0.45f, 0.80f, 0.35f);
static const MyGUI::Colour COLOUR_UNKNOWN(0.90f, 0.70f, 0.25f);
static const MyGUI::Colour COLOUR_INCOMPATIBLE(0.90f, 0.30f, 0.25f);

static MyGUI::Colour fontColour(const std::string& name)
{
    return MyGUI::Colour::parse(MyGUI::LanguageManager::getInstance().replaceTags("#{fontcolour=" + name + "}"));
}

static bool isLocalAddress(const std::string& addr)
{
    return addr.rfind("127.0.0.1:", 0) == 0 || addr.rfind("localhost:", 0) == 0;
}

// N1: one format for every server, never decorated: "0.9.0", "0.8.1", "?" (no answer)
static std::string shownVersion(const BrowserServerEntry& sd)
{
    return sd.version.empty() ? "?" : sd.version;
}

static const char* tabName(GUIServerBrowser::Tab tab)
{
    switch (tab)
    {
        case GUIServerBrowser::Tab::Favorites: return "favorites";
        case GUIServerBrowser::Tab::Direct: return "direct";
        default: return "internet";
    }
}

// Columns of the server list (F10: MWNetRowList, which sorts them); the name takes the room left; players are sorted
// descending first (most players on top)
static const std::vector<MWNetRowList::Column> COLUMNS = {
    { "name", "Name", 0 },
    { "version", "Version", 80 },
    { "players", "Players", 86, MyGUI::Align::Left, false },
    { "ping", "Ping", 70 },
    { "mode", "Mode", 100 },
};

GUIServerBrowser::GUIServerBrowser()
    : WindowModal("tes3mp_server_browser.layout")
    , mPing(std::make_shared<BrowserPingState>())
{
    mViewSize = MyGUI::RenderManager::getInstance().getViewSize();
    fitToScreen();
    setVisible(false);

    getWidget(mTabs,                 "Tabs");
    getWidget(mListPanel,            "ListPanel");
    getWidget(mDirectPanel,          "DirectPanel");
    getWidget(mCard,                 "Card");
    getWidget(mServerList,           "ServerList");
    getWidget(mCardName,             "CardName");
    getWidget(mCardAddress,          "CardAddress");
    getWidget(mCardVersion,          "CardVersion");
    getWidget(mCardCompat,           "CardCompat");
    getWidget(mCardPlayers,          "CardPlayers");
    getWidget(mCardPing,             "CardPing");
    getWidget(mCardMode,             "CardMode");
    getWidget(mCardPassword,         "CardPassword");
    getWidget(mPlayerList,           "PlayerList");
    getWidget(mEditAddress,          "EditAddress");
    getWidget(mButtonRefresh,        "ButtonRefresh");
    getWidget(mButtonJoin,           "ButtonJoin");
    getWidget(mButtonCancel,         "ButtonCancel");
    getWidget(mButtonFavorite,       "ButtonFavorite");
    getWidget(mButtonDirectJoin,     "ButtonDirectJoin");
    getWidget(mButtonDirectFavorite, "ButtonDirectFavorite");
    getWidget(mFilterCheck,          "FilterCheck");
    getWidget(mStatusLabel,          "StatusLabel");

    mTabs->eventTabChangeSelect += MyGUI::newDelegate(this, &GUIServerBrowser::onTabChanged);
    mServerList->setColumns(COLUMNS);
    mServerList->eventSelectionChanged += MyGUI::newDelegate(this, &GUIServerBrowser::onSelectionChanged);
    mServerList->eventRowActivated += MyGUI::newDelegate(this, &GUIServerBrowser::onRowActivated);
    mServerList->eventSortChanged += MyGUI::newDelegate(this, &GUIServerBrowser::onSortChanged);
    mServerList->eventUnhandledKey += MyGUI::newDelegate(this, &GUIServerBrowser::onUnhandledKey);

    mButtonRefresh->eventMouseButtonClick        += MyGUI::newDelegate(this, &GUIServerBrowser::onRefreshClicked);
    mButtonJoin->eventMouseButtonClick           += MyGUI::newDelegate(this, &GUIServerBrowser::onJoinClicked);
    mButtonCancel->eventMouseButtonClick         += MyGUI::newDelegate(this, &GUIServerBrowser::onCancelClicked);
    mButtonFavorite->eventMouseButtonClick       += MyGUI::newDelegate(this, &GUIServerBrowser::onFavoriteClicked);
    mButtonDirectJoin->eventMouseButtonClick     += MyGUI::newDelegate(this, &GUIServerBrowser::onDirectJoinClicked);
    mButtonDirectFavorite->eventMouseButtonClick += MyGUI::newDelegate(this, &GUIServerBrowser::onDirectFavoriteClicked);
    mFilterCheck->eventCheckChanged              += MyGUI::newDelegate(this, &GUIServerBrowser::onFilterChanged);

    const std::string defaultAddress = Settings::Manager::getString("destinationAddress", "General");
    const int defaultPort = Settings::Manager::getInt("port", "General");
    mEditAddress->setCaption(defaultAddress + ":" + std::to_string(defaultPort));

    loadPreferences();
    setShowIncompatible(mShowIncompatible);
    selectTab(Tab::Internet);

    // T108b (P175): the reason of a refusal or of a disconnection that brought the player back here
    const std::string& lastErr = Main::get().getNetworking()->getLastError();
    if (!lastErr.empty())
    {
        showError(lastErr);
        Main::get().getNetworking()->setLastError("");
    }

    startQuery();
}

GUIServerBrowser::~GUIServerBrowser()
{
    mPing->closed = true; // P177: a ping thread still running keeps the shared state alive and writes nothing here
    if (mQueryThread.joinable())
        mQueryThread.join();
}

void GUIServerBrowser::onOpen()
{
    WindowModal::onOpen();
    // N1: arrows and Enter act on the server list
    MyGUI::InputManager::getInstance().setKeyFocusWidget(mServerList);
}
void GUIServerBrowser::loadPreferences()
{
    std::ifstream file(Main::getUserConfigPath() / "mwnet-browser.cfg");
    std::string line;
    while (std::getline(file, line))
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.rfind("favorite=", 0) == 0)
        {
            const std::string addr = line.substr(9);
            std::string host;
            unsigned short port;
            if (splitAddress(addr, host, port) && std::find(mFavorites.begin(), mFavorites.end(), addr) == mFavorites.end())
                mFavorites.push_back(addr);
        }
        else if (line.rfind("showIncompatible=", 0) == 0)
            mShowIncompatible = line.substr(17) == "1";
        else if (line.rfind("sort=", 0) == 0)
        {
            const std::string value = line.substr(5);
            const size_t colon = value.find(':');
            setSort(value.substr(0, colon), colon == std::string::npos || value.substr(colon + 1) != "desc");
        }
    }
}

void GUIServerBrowser::savePreferences() const
{
    const std::filesystem::path path = Main::getUserConfigPath() / "mwnet-browser.cfg";
    std::ofstream file(path, std::ios::trunc);
    if (!file)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "Server browser: cannot write %s", path.string().c_str());
        return;
    }
    file << "# MWNet-Coop server browser: favourite servers and filter\n";
    file << "showIncompatible=" << (mShowIncompatible ? 1 : 0) << "\n";
    file << "sort=" << sortText() << "\n";
    for (const std::string& addr : mFavorites)
        file << "favorite=" << addr << "\n";
}


void GUIServerBrowser::showError(const std::string& error)
{
    mError = oneLine(error);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: %s", mError.c_str());
    updateStatus();
}

void GUIServerBrowser::updateStatus()
{
    if (!mError.empty())
    {
        mStatusLabel->setCaption(mError);
        mStatusLabel->setTextColour(COLOUR_INCOMPATIBLE);
        return;
    }
    mStatusLabel->setTextColour(fontColour("normal"));
    if (mTab == Tab::Direct)
        mStatusLabel->setCaption("Type the address of a server and its port, then Join.");
    else if (mQueryRunning) // N1b: the wait is shown, a dot more every 0.4 s
        mStatusLabel->setCaption("Refreshing" + std::string(mRefreshDots, '.'));
    else
    {
        size_t total = 0;
        for (const BrowserServerEntry& sd : mServers)
            if (mTab == Tab::Internet || sd.favorite)
                ++total;
        const size_t shown = mListed.size();
        std::string status = std::to_string(shown) + " server(s) shown";
        if (shown < total)
            status += ", " + std::to_string(total - shown) + " incompatible hidden";
        if (mTab == Tab::Favorites && total == 0)
            status = "No favourite yet: select a server, then Add to favourites";
        else if (mTab == Tab::Internet && mServers.empty())
            status = "No server answered. Check your connection, then Refresh";
        status += ".";
        if (!mUpdatedAt.empty())
            status += " Updated at " + mUpdatedAt + ".";
        mStatusLabel->setCaption(status);
    }
}

void GUIServerBrowser::updateRefreshing(float dt)
{
    const bool running = mQueryRunning;
    if (mButtonRefresh->getEnabled() == running)
        mButtonRefresh->setEnabled(!running);
    if (!running)
    {
        mRefreshAnim = 0.f;
        return;
    }
    mRefreshAnim += dt;
    const int dots = 1 + static_cast<int>(mRefreshAnim / 0.4f) % 3;
    if (dots != mRefreshDots)
    {
        mRefreshDots = dots;
        updateStatus();
    }
}

void GUIServerBrowser::fitToScreen()
{
    // N1b: the layout is drawn at its full size; its widgets follow a smaller window by their alignments
    static const MyGUI::IntSize FULL_SIZE(1089, 642);
    const MyGUI::IntSize view = mTestView.width > 0 ? mTestView : mViewSize;
    mMainWidget->setSize(std::min(FULL_SIZE.width, view.width - 16), std::min(FULL_SIZE.height, view.height - 16));
    center();
}

void GUIServerBrowser::fitToTestView(const MyGUI::IntSize& view)
{
    mTestView = view;
    fitToScreen();
}

void GUIServerBrowser::refresh()
{
    // T108b (P175): a refusal or a disconnection reason stays shown until the player acts
    const std::string& lastErr = Main::get().getNetworking()->getLastError();
    if (!lastErr.empty())
    {
        showError(lastErr);
        Main::get().getNetworking()->setLastError("");
    }
    if (mQueryRunning)
    {
        mRefreshPending = true; // T108b: a favourite added during a query is listed by the next one
        return;
    }
    mServers.clear();
    populateList();
    startQuery();
    mRefreshAnim = 0.f;
    mRefreshDots = 1;
    updateRefreshing(0.f);
    updateStatus();
}
void GUIServerBrowser::startQuery()
{
    mQueryDone    = false;
    mQueryRunning = true;

    if (mQueryThread.joinable())
        mQueryThread.join();

    const std::vector<std::string> favorites = mFavorites;
    mQueryThread = std::thread([this, favorites]()
    {
        MasterQuery mq;
        mq.setServer(MASTER_SERVER_ADDR, MASTER_SERVER_PORT);
        auto result = mq.query();

        // Build entries first (without ping)
        std::vector<BrowserServerEntry> tmp;
        std::vector<std::pair<std::string, unsigned short>> pingTargets;
        for (auto& kv : result)
        {
            BrowserServerEntry entry;
            entry.addrRak   = kv.first;
            entry.queryData = kv.second;
            std::string host = kv.first.ToString(false);
            unsigned short port = kv.first.GetPort();
            entry.addr = host + ":" + std::to_string(port);
            entry.ping = -1;
            entry.version = kv.second.GetVersion();
            pingTargets.push_back({host, port});
            tmp.push_back(std::move(entry));
        }

        // T108a: servers of this computer (ports 25565 to 25569), listed when they answer with one of our versions;
        // T108b: favourites, always listed
        std::vector<std::string> extraAddrs;
        for (unsigned short port = 25565; port < 25570; ++port)
            extraAddrs.push_back("127.0.0.1:" + std::to_string(port));
        for (const std::string& addr : favorites)
            if (std::find(extraAddrs.begin(), extraAddrs.end(), addr) == extraAddrs.end())
                extraAddrs.push_back(addr);
        for (const std::string& addr : extraAddrs)
        {
            std::string host;
            unsigned short port;
            if (!splitAddress(addr, host, port))
                continue;
            if (std::none_of(tmp.begin(), tmp.end(), [&](const BrowserServerEntry& e) { return e.addr == addr; }))
                pingTargets.push_back({ host, port });
        }

        // Ping all servers in parallel (single 2s wait for all)
        std::map<std::string, std::string> answers;
        auto pings = MasterQuery::pingServers(pingTargets, &answers);
        for (const std::string& addr : extraAddrs)
        {
            if (std::any_of(tmp.begin(), tmp.end(), [&](const BrowserServerEntry& e) { return e.addr == addr; }))
                continue;
            const bool favorite = std::find(favorites.begin(), favorites.end(), addr) != favorites.end();
            const bool answered = answers.count(addr) != 0;
            if (!answered && !favorite)
                continue;
            BrowserServerEntry entry;
            entry.addr = addr;
            entry.addrRak.FromString(addr.c_str(), ':');
            entry.queryData.SetName(answered ? ("Port " + addr.substr(addr.rfind(':') + 1) + " of this computer").c_str()
                                             : "(no answer)");
            entry.queryData.SetGameMode(answered ? "local" : "");
            entry.queryData.SetPlayers(0);
            entry.queryData.SetMaxPlayers(0);
            entry.queryData.SetPassword(0);
            entry.ping = -1;
            tmp.push_back(std::move(entry));
        }

        const VersionCheck::Info own = VersionCheck::own();
        for (auto& entry : tmp)
        {
            auto it = pings.find(entry.addr);
            if (it != pings.end())
                entry.ping = it->second;
            entry.favorite = std::find(favorites.begin(), favorites.end(), entry.addr) != favorites.end();

            // T108b: version and protocol from the ping answer of our servers, else the version announced to the
            // master server (protocol unknown: TES3MP 0.8.1 servers do not give it)
            PingAnswer answer;
            auto text = answers.find(entry.addr);
            if (text != answers.end() && parsePingAnswer(text->second, answer))
            {
                entry.version = answer.version;
                entry.protocol = answer.protocol;
                if (!answer.name.empty())
                    entry.queryData.SetName(answer.name.c_str());
                if (answer.maxPlayers >= 0 && entry.queryData.GetMaxPlayers() == 0)
                    entry.queryData.SetMaxPlayers(answer.maxPlayers);
                if (answer.passworded >= 0)
                    entry.queryData.SetPassword(answer.passworded);
            }
            entry.compatible = !entry.version.empty() && entry.version == own.version
                && (entry.protocol < 0 || entry.protocol == static_cast<int>(own.protocol));
        }

        {
            std::lock_guard<std::mutex> lock(mServersMutex);
            mPendingServers = std::move(tmp);
        }
        mQueryDone    = true;
        mQueryRunning = false;
    });
}


bool GUIServerBrowser::isFavorite(const std::string& addr) const
{
    return std::find(mFavorites.begin(), mFavorites.end(), addr) != mFavorites.end();
}

const BrowserServerEntry* GUIServerBrowser::selectedEntry() const
{
    if (mSelectedAddr.empty())
        return nullptr;
    for (size_t index : mListed)
        if (mServers[index].addr == mSelectedAddr)
            return &mServers[index];
    return nullptr;
}

std::string GUIServerBrowser::compatibilityText(const BrowserServerEntry& sd) const
{
    if (sd.version.empty())
        return "No answer: version unknown.";
    if (sd.compatible)
        return "Compatible with your client.";
    const VersionCheck::Info own = VersionCheck::own();
    if (sd.version == own.version)
        return "Incompatible: protocol " + std::to_string(sd.protocol) + ", your client uses protocol "
            + std::to_string(own.protocol) + ".";
    return "Incompatible: your client runs TES3MP " + own.version + ".";
}

void GUIServerBrowser::populateList()
{
    // Compatibility against the version of the client now (the test bench may change it between two lists)
    const VersionCheck::Info own = VersionCheck::own();
    for (BrowserServerEntry& sd : mServers)
    {
        sd.compatible = !sd.version.empty() && sd.version == own.version
            && (sd.protocol < 0 || sd.protocol == static_cast<int>(own.protocol));
        sd.favorite = isFavorite(sd.addr);
    }

    // Sort: favourites first, then most players; equal players sorted by ping asc; unqueried (-1) go last
    // (N2: sort by column)
    std::vector<size_t> order(mServers.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [this](size_t a, size_t b) {
        if (mServers[a].favorite != mServers[b].favorite)
            return mServers[a].favorite;
        int pa = mServers[a].ping, pb = mServers[b].ping;
        bool aQueried = pa >= 0, bQueried = pb >= 0;
        if (!aQueried && !bQueried)
            return std::string(mServers[a].queryData.GetName()) < std::string(mServers[b].queryData.GetName());
        if (!aQueried) return false;
        if (!bQueried) return true;
        int playersA = mServers[a].queryData.GetPlayers();
        int playersB = mServers[b].queryData.GetPlayers();
        if (playersA != playersB) return playersA > playersB; // most players first
        return pa < pb; // equal players: lower ping first
    });
    // F10: rows of the list widget, in the default order; the list sorts them by the chosen column (N1, user 04/12),
    // ties in the default order, unknown values (no answer) last (N2: icons and tool tips in the cells)
    mListed.clear();
    std::vector<MWNetRowList::Row> rows;
    for (size_t i : order)
    {
        if (mTab == Tab::Direct)
            break;
        const BrowserServerEntry& sd = mServers[i];
        if (mTab == Tab::Favorites && !sd.favorite)
            continue;
        // T108b: incompatible servers hidden unless asked; a favourite without answer stays (version unknown)
        if (!sd.compatible && !mShowIncompatible && !sd.version.empty())
            continue;

        std::string name = sd.queryData.GetName();
        if (name.empty())
            name = "(unnamed)";
        if (sd.favorite)
            name = "* " + name; // N2: star icon
        MWNetRowList::Row row;
        row.key = sd.addr;
        row.dimmed = !sd.compatible && !sd.version.empty();
        row.cells.resize(COLUMNS.size());
        row.cells[0].text = name;
        row.cells[0].sortText = sd.queryData.GetName(); // without the favourite mark
        row.cells[1].text = shownVersion(sd);
        row.cells[1].unknown = sd.version.empty();
        // N1: compatibility in colour, on the version cell
        row.cells[1].colour = sd.version.empty() ? COLOUR_UNKNOWN : (sd.compatible ? COLOUR_COMPATIBLE : COLOUR_INCOMPATIBLE);
        row.cells[2].text = std::to_string(sd.queryData.GetPlayers()) + "/" + std::to_string(sd.queryData.GetMaxPlayers());
        row.cells[2].sortNumber = sd.queryData.GetPlayers();
        row.cells[3].text = sd.ping >= 0 ? std::to_string(sd.ping) + " ms" : "---";
        row.cells[3].sortNumber = sd.ping;
        row.cells[3].unknown = sd.ping < 0;
        row.cells[4].text = sd.queryData.GetGameMode();
        rows.push_back(std::move(row));
        mListed.push_back(i);
    }
    mServerList->setRows(std::move(rows));

    updateSelection();
}

void GUIServerBrowser::updateSelection()
{
    mServerList->setSelectedKey(mSelectedAddr);
    updateDetails();
    updateStatus();
}

void GUIServerBrowser::updateDetails()
{
    mPlayerList->removeAllItems();
    const BrowserServerEntry* sd = selectedEntry();
    if (sd == nullptr)
    {
        mCardName->setCaption("No server selected");
        for (MyGUI::TextBox* box : { mCardAddress, mCardVersion, mCardCompat, mCardPlayers, mCardPing, mCardMode, mCardPassword })
            box->setCaption("");
        mButtonJoin->setEnabled(false);
        mButtonFavorite->setCaption("Add to favourites");
        mButtonFavorite->setEnabled(false);
        return;
    }

    mCardName->setCaption(sd->queryData.GetName());
    mCardAddress->setCaption(sd->addr + (isLocalAddress(sd->addr) ? "  (this computer)" : ""));
    std::string version = sd->version.empty() ? "unknown" : "TES3MP " + sd->version;
    if (sd->protocol >= 0)
        version += ", protocol " + std::to_string(sd->protocol);
    mCardVersion->setCaption(version);
    mCardCompat->setCaption(compatibilityText(*sd));
    mCardCompat->setTextColour(sd->version.empty() ? COLOUR_UNKNOWN : (sd->compatible ? COLOUR_COMPATIBLE : COLOUR_INCOMPATIBLE));
    mCardPlayers->setCaption(std::to_string(sd->queryData.GetPlayers()) + " / " + std::to_string(sd->queryData.GetMaxPlayers()));
    mCardPing->setCaption(sd->ping >= 0 ? std::to_string(sd->ping) + " ms" : "---");
    mCardMode->setCaption(sd->queryData.GetGameMode());
    mCardPassword->setCaption(sd->version.empty() ? "unknown" : (sd->queryData.GetPassword() ? "yes" : "no"));
    for (const auto& player : sd->queryData.players)
        mPlayerList->addItem(player);

    mButtonJoin->setEnabled(true);
    mButtonFavorite->setCaption(sd->favorite ? "Remove from favourites" : "Add to favourites");
    mButtonFavorite->setEnabled(true);
}

void GUIServerBrowser::onTabChanged(MyGUI::TabControl* /*sender*/, size_t index)
{
    selectTab(static_cast<Tab>(std::min<size_t>(index, 2)));
}

void GUIServerBrowser::selectTab(Tab tab)
{
    mTab = tab;
    if (mTabs->getIndexSelected() != static_cast<size_t>(tab))
        mTabs->setIndexSelected(static_cast<size_t>(tab));
    const bool direct = tab == Tab::Direct;
    mListPanel->setVisible(!direct);
    mCard->setVisible(!direct);
    mDirectPanel->setVisible(direct);
    populateList();
    MyGUI::InputManager::getInstance().setKeyFocusWidget(direct ? static_cast<MyGUI::Widget*>(mEditAddress) : mServerList);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: tab %s", tabName(tab));
}

bool GUIServerBrowser::selectServer(const std::string& addr)
{
    for (size_t index : mListed)
    {
        if (mServers[index].addr != addr)
            continue;
        mSelectedAddr = addr;
        updateSelection(); // scrolled into view by the list
        return true;
    }
    return false;
}

void GUIServerBrowser::onSelectionChanged(MWNetRowList* /*sender*/, const std::string& addr)
{
    mSelectedAddr = addr;
    updateDetails();
    updateStatus();
}

void GUIServerBrowser::onRowActivated(MWNetRowList* /*sender*/, const std::string& addr)
{
    if (selectServer(addr))
        onJoinClicked(nullptr);
}

void GUIServerBrowser::onUnhandledKey(MWNetRowList* /*sender*/, MyGUI::KeyCode key)
{
    if (key == MyGUI::KeyCode::F5)
        onRefreshClicked(nullptr);
}

bool GUIServerBrowser::pressKey(const std::string& key)
{
    static const std::map<std::string, MyGUI::KeyCode> KEYS = { { "up", MyGUI::KeyCode::ArrowUp },
        { "down", MyGUI::KeyCode::ArrowDown }, { "home", MyGUI::KeyCode::Home }, { "end", MyGUI::KeyCode::End },
        { "pageup", MyGUI::KeyCode::PageUp }, { "pagedown", MyGUI::KeyCode::PageDown },
        { "enter", MyGUI::KeyCode::Return }, { "f5", MyGUI::KeyCode::F5 } };
    const auto it = KEYS.find(key);
    if (it == KEYS.end())
        return false;
    mServerList->injectKey(it->second);
    return true;
}

bool GUIServerBrowser::clickHeader(const std::string& column)
{
    return mServerList->clickHeader(column);
}

void GUIServerBrowser::clickFilterCheck()
{
    mFilterCheck->toggle();
}

bool GUIServerBrowser::clickRefresh()
{
    if (!mButtonRefresh->getEnabled())
        return false;
    onRefreshClicked(mButtonRefresh);
    return true;
}

void GUIServerBrowser::onRefreshClicked(MyGUI::Widget* /*sender*/)
{
    if (mQueryRunning) // N1b: Refresh is greyed while a query runs (F5 too)
        return;
    mError.clear();
    refresh();
}

void GUIServerBrowser::onJoinClicked(MyGUI::Widget* /*sender*/)
{
    const BrowserServerEntry* sd = selectedEntry();
    if (sd != nullptr)
        doConnect(sd->addr);
}

void GUIServerBrowser::onDirectJoinClicked(MyGUI::Widget* /*sender*/)
{
    const std::string addr = mEditAddress->getCaption().asUTF8();
    if (!addr.empty())
        doConnect(addr);
}

void GUIServerBrowser::onDirectFavoriteClicked(MyGUI::Widget* /*sender*/)
{
    addFavorite(mEditAddress->getCaption().asUTF8());
}

void GUIServerBrowser::onCancelClicked(MyGUI::Widget* /*sender*/)
{
    cancel();
}

void GUIServerBrowser::cancel()
{
    // T108b (P173): back to the main menu (single player possible, Quit is there), not out of the game
    setVisible(false);
    MWBase::WindowManager* windowManager = MWBase::Environment::get().getWindowManager();
    if (MWBase::Environment::get().getStateManager()->getState() == MWBase::StateManager::State_NoGame
        && !windowManager->containsMode(MWGui::GM_MainMenu))
        windowManager->pushGuiMode(MWGui::GM_MainMenu);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: cancelled, back to the main menu");
}

void GUIServerBrowser::onFavoriteClicked(MyGUI::Widget* /*sender*/)
{
    const BrowserServerEntry* sd = selectedEntry();
    if (sd == nullptr)
        return;
    const std::string addr = sd->addr;
    if (sd->favorite)
        removeFavorite(addr);
    else
        addFavorite(addr);
}

void GUIServerBrowser::onFilterChanged(MWNetCheckBox* /*sender*/, bool checked)
{
    setShowIncompatible(checked);
    savePreferences();
}

bool GUIServerBrowser::addFavorite(const std::string& addr)
{
    std::string host;
    unsigned short port;
    if (!splitAddress(addr, host, port))
    {
        showError("Not a server address (host:port): " + addr);
        return false;
    }
    if (!isFavorite(addr))
        mFavorites.push_back(addr);
    savePreferences();
    mError.clear();
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: favourite added %s", addr.c_str());
    populateList();
    refresh();
    return true;
}

bool GUIServerBrowser::removeFavorite(const std::string& addr)
{
    auto it = std::find(mFavorites.begin(), mFavorites.end(), addr);
    if (it == mFavorites.end())
        return false;
    mFavorites.erase(it);
    savePreferences();
    mError.clear();
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: favourite removed %s", addr.c_str());
    populateList();
    refresh();
    return true;
}

std::string GUIServerBrowser::sortText() const
{
    // F10: the sort is the list's
    if (mServerList->getSortKey().empty())
        return "default";
    return mServerList->getSortKey() + (mServerList->getSortAscending() ? ":asc" : ":desc");
}

bool GUIServerBrowser::setSort(const std::string& column, bool ascending)
{
    const bool known = std::any_of(COLUMNS.begin(), COLUMNS.end(), [&](const MWNetRowList::Column& c) { return c.key == column; });
    if (!known && column != "default")
        return false;
    mServerList->setSort(known ? column : std::string(), ascending);
    updateSelection();
    return true;
}

void GUIServerBrowser::onSortChanged(MWNetRowList* /*sender*/, const std::string& /*column*/, bool /*ascending*/)
{
    // Already sorted by the list
    savePreferences();
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: sorted by %s", sortText().c_str());
}

void GUIServerBrowser::setShowIncompatible(bool show)
{
    mShowIncompatible = show;
    mFilterCheck->setChecked(show);
    populateList();
}

std::string GUIServerBrowser::describe() const
{
    std::ostringstream out;
    out << "visible=" << (isVisible() ? 1 : 0)
        << " mainmenu=" << (MWBase::Environment::get().getWindowManager()->containsMode(MWGui::GM_MainMenu) ? 1 : 0)
        << " querying=" << (mQueryRunning ? 1 : 0) << " pinging=" << (mPing->running ? 1 : 0)
        << " incompatible=" << (mShowIncompatible ? "shown" : "hidden") << " sort=" << sortText() << " tab=" << tabName(mTab)
        << " listed=" << mListed.size() << "/" << mServers.size() << " favorites=";
    for (size_t i = 0; i < mFavorites.size(); ++i)
        out << (i ? "," : "") << mFavorites[i];
    out << " status=\"" << mStatusLabel->getCaption().asUTF8() << "\"";
    // N1b: wait shown during a query, Refresh greyed, lit rows, window size fitted to the screen
    const MyGUI::IntSize size = mMainWidget->getSize();
    out << " refreshing=" << (mStatusLabel->getCaption().asUTF8().rfind("Refreshing", 0) == 0 ? 1 : 0)
        << " refreshbutton=" << (mButtonRefresh->getEnabled() ? 1 : 0) << " stripes=" << mServerList->getStripeCount()
        << " size=" << size.width << "x" << size.height << " listwidth=" << mServerList->getWidth()
        << " cardleft=" << mCard->getLeft();
    // F10: widgets as shown (check box, headers, row selected in the list)
    out << " check=" << (mFilterCheck->getChecked() ? 1 : 0) << " headers=\"" << mServerList->describeHeaders()
        << "\" listselected=\"" << (mServerList->getSelectedIndex() >= 0 ? mServerList->getSelectedKey() : "") << "\"";
    // N1: selection and card (address, version, compatibility as shown)
    out << " selected=\"" << mSelectedAddr << "\" card=\"" << mCardName->getCaption().asUTF8() << "|"
        << mCardAddress->getCaption().asUTF8() << "|" << mCardVersion->getCaption().asUTF8() << "|"
        << mCardCompat->getCaption().asUTF8() << "\" join=" << (mButtonJoin->getEnabled() ? 1 : 0);
    // Rows as shown (sorted by the list)
    for (size_t r = 0; r < mServerList->getRowCount(); ++r)
    {
        const MWNetRowList::Row& row = mServerList->getRow(r);
        const auto found = std::find_if(mServers.begin(), mServers.end(), [&](const BrowserServerEntry& e) { return e.addr == row.key; });
        if (found == mServers.end())
            continue;
        const BrowserServerEntry& sd = *found;
        out << " | " << sd.addr << " name=\"" << sd.queryData.GetName() << "\" version=" << (sd.version.empty() ? "?" : sd.version)
            << " protocol=" << sd.protocol << " compatible=" << (sd.compatible ? 1 : 0) << " favorite=" << (sd.favorite ? 1 : 0)
            << " max=" << sd.queryData.GetMaxPlayers() << " shown=" << row.cells[1].text
            << " local=" << (isLocalAddress(sd.addr) ? 1 : 0);
    }
    return out.str();
}

void GUIServerBrowser::doConnect(const std::string& addr)
{
    std::string host;
    unsigned short port;
    if (!splitAddress(addr, host, port))
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR,
            "GUIServerBrowser::doConnect: invalid address '%s'", addr.c_str());
        showError("Not a server address (host:port): " + addr);
        return;
    }

    mError.clear();
    if (Main::connectTo(host, port))
    {
        // sNewGamePending is now set; engine.cpp render loop will call newGame()
        setVisible(false);
    }
    else
    {
        // T108b (P175): the reason given by Networking (version, not one of our servers, full, unreachable...)
        std::string error = Main::get().getNetworking()->getLastError();
        if (error.empty())
            error = "Connection failed. Check the address and try again.";
        // A server that is not ours does not give its version at the connection: the one it announced, if listed
        const VersionCheck::Info own = VersionCheck::own();
        for (const BrowserServerEntry& sd : mServers)
            if (sd.addr == addr && !sd.version.empty() && sd.version != own.version)
                error += " The server announces TES3MP " + sd.version + ".";
        showError(error);
    }
}

bool GUIServerBrowser::pingNow()
{
    if (mServers.empty() || mQueryRunning)
        return false;
    if (!mPing->running)
    {
        mPingTimer = 0.f;
        startPingRefresh();
    }
    return mPing->running;
}

void GUIServerBrowser::startPingRefresh()
{
    if (mQueryRunning || mPing->running)
        return;

    std::vector<std::pair<std::string, unsigned short>> targets;
    for (auto& s : mServers)
    {
        std::string host;
        unsigned short port;
        if (splitAddress(s.addr, host, port))
            targets.push_back({host, port});
    }
    if (targets.empty()) return;

    // P177: the thread owns a share of the state, never the browser, which may be destroyed before it ends
    std::shared_ptr<BrowserPingState> state = mPing;
    state->running = true;
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_VERBOSE, "Server browser: ping refresh of %d server(s)", (int) targets.size());
    std::thread([state, targets]() {
        auto pings = MasterQuery::pingServers(targets);
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->results = std::move(pings);
        }
        state->done = true;
        state->running = false;
        if (state->closed)
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: ping refresh ended after the browser was closed, results dropped");
    }).detach();
}

void GUIServerBrowser::onFrame(float dt)
{
    // P176: recentred when the game window size changes
    const MyGUI::IntSize viewSize = MyGUI::RenderManager::getInstance().getViewSize();
    if (viewSize != mViewSize)
    {
        mViewSize = viewSize;
        fitToScreen();
    }
    updateRefreshing(dt);

    if (mQueryDone)
    {
        mQueryDone = false;
        mPingTimer = 0.f;
        {
            std::lock_guard<std::mutex> lock(mServersMutex);
            mServers = std::move(mPendingServers);
            mPendingServers.clear();
        }
        mUpdatedAt = clockText();
        populateList();
    }

    if (mPing->done)
    {
        mPing->done = false;
        {
            std::lock_guard<std::mutex> lock(mPing->mutex);
            for (auto& s : mServers)
            {
                auto it = mPing->results.find(s.addr);
                if (it != mPing->results.end())
                    s.ping = it->second;
            }
            mPing->results.clear();
        }
        populateList();
    }

    if (mRefreshPending && !mQueryRunning)
    {
        mRefreshPending = false;
        refresh();
    }

    if (!mServers.empty() && !mQueryRunning && !mPing->running)
    {
        mPingTimer += dt;
        if (mPingTimer >= 5.f)
        {
            mPingTimer = 0.f;
            startPingRefresh();
        }
    }
}
