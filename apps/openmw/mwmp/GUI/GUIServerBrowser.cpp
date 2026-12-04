#include "GUIServerBrowser.hpp"

#include <algorithm>
#include <fstream>
#include <mutex>
#include <numeric>
#include <set>
#include <sstream>

#include <MyGUI_Gui.h>
#include <MyGUI_FontManager.h>
#include <MyGUI_IFont.h>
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

// Column widths of the server list, in characters of its monospaced font
static const size_t NAME_WIDTH = 22;
static const size_t VERSION_WIDTH = 9;
static const size_t PLAYERS_WIDTH = 8;
static const size_t PING_WIDTH = 7;

static std::string padRight(const std::string& s, size_t width)
{
    if (s.size() >= width) return s.substr(0, width);
    return s + std::string(width - s.size(), ' ');
}

// Measure pixel width of a UTF-8 string using a named MyGUI font.
static int measureTextPx(const std::string& text, const std::string& fontName)
{
    MyGUI::IFont* font = MyGUI::FontManager::getInstance().getByName(fontName);
    if (!font) return static_cast<int>(text.size() * 8); // fallback
    float w = 0.f;
    for (unsigned char c : text)
    {
        const MyGUI::GlyphInfo* g = font->getGlyphInfo(static_cast<MyGUI::Char>(c));
        if (g) w += g->advance;
    }
    return static_cast<int>(w);
}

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

GUIServerBrowser::GUIServerBrowser()
    : WindowModal("tes3mp_server_browser.layout")
{
    center();
    mViewSize = MyGUI::RenderManager::getInstance().getViewSize();
    setVisible(false);

    getWidget(mServerList,       "ServerList");
    getWidget(mColHeaderVersion,  "ColHeaderVersion");
    getWidget(mColHeaderPlayers,  "ColHeaderPlayers");
    getWidget(mColHeaderPing,     "ColHeaderPing");
    getWidget(mColHeaderGamemode, "ColHeaderGamemode");
    getWidget(mServerName,        "ServerName");
    getWidget(mServerPlayers,     "ServerPlayers");
    getWidget(mServerGamemode,    "ServerGamemode");
    getWidget(mServerPing,        "ServerPing");
    getWidget(mPlayerList,        "PlayerList");
    getWidget(mEditAddress,       "EditAddress");
    getWidget(mButtonRefresh,     "ButtonRefresh");
    getWidget(mButtonConnect,     "ButtonConnect");
    getWidget(mButtonCancel,      "ButtonCancel");
    getWidget(mButtonAddFavorite,    "ButtonAddFavorite");
    getWidget(mButtonRemoveFavorite, "ButtonRemoveFavorite");
    getWidget(mButtonFilter,         "ButtonFilter");
    getWidget(mStatusLabel,       "StatusLabel");

    mServerList->eventListSelectAccept   += MyGUI::newDelegate(this, &GUIServerBrowser::onServerSelected);
    mServerList->eventListChangePosition += MyGUI::newDelegate(this, &GUIServerBrowser::onServerSelected);

    mButtonRefresh->eventMouseButtonClick += MyGUI::newDelegate(this, &GUIServerBrowser::onRefreshClicked);
    mButtonConnect->eventMouseButtonClick += MyGUI::newDelegate(this, &GUIServerBrowser::onConnectClicked);
    mButtonCancel->eventMouseButtonClick  += MyGUI::newDelegate(this, &GUIServerBrowser::onCancelClicked);
    mButtonAddFavorite->eventMouseButtonClick    += MyGUI::newDelegate(this, &GUIServerBrowser::onAddFavoriteClicked);
    mButtonRemoveFavorite->eventMouseButtonClick += MyGUI::newDelegate(this, &GUIServerBrowser::onRemoveFavoriteClicked);
    mButtonFilter->eventMouseButtonClick         += MyGUI::newDelegate(this, &GUIServerBrowser::onFilterClicked);

    mButtonConnect->setEnabled(true);

    const std::string defaultAddress = Settings::Manager::getString("destinationAddress", "General");
    const int defaultPort = Settings::Manager::getInt("port", "General");
    mEditAddress->setCaption(defaultAddress + ":" + std::to_string(defaultPort));

    loadPreferences();
    setShowIncompatible(mShowIncompatible);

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
    if (mQueryThread.joinable())
        mQueryThread.join();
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
        mStatusLabel->setCaption(mError);
    else if (mQueryRunning && mServers.empty())
        mStatusLabel->setCaption("Querying servers...");
    else
    {
        const size_t shown = mServerList->getItemCount();
        std::string status = std::to_string(shown) + " server(s) shown";
        if (shown < mServers.size())
            status += ", " + std::to_string(mServers.size() - shown) + " incompatible hidden";
        mStatusLabel->setCaption(status + ".");
    }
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
    mServerList->removeAllItems();
    mPlayerList->removeAllItems();
    updateStatus();
    startQuery();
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

void GUIServerBrowser::populateList()
{
    // Preserve selection across refreshes
    size_t prevSelected = mServerList->getIndexSelected();
    size_t* prevData = (prevSelected != MyGUI::ITEM_NONE)
        ? mServerList->getItemDataAt<size_t>(prevSelected, false) : nullptr;
    size_t prevRealIndex = prevData ? *prevData : MyGUI::ITEM_NONE;

    // Sort: favourites first, then most players; equal players sorted by ping asc; unqueried (-1) go last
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

    mServerList->removeAllItems();

    // Compatibility against the version of the client now (the test bench may change it between two lists)
    const VersionCheck::Info own = VersionCheck::own();
    for (BrowserServerEntry& sd : mServers)
        sd.compatible = !sd.version.empty() && sd.version == own.version
            && (sd.protocol < 0 || sd.protocol == static_cast<int>(own.protocol));

    for (size_t i : order)
    {
        const BrowserServerEntry& sd = mServers[i];
        // T108b: incompatible servers hidden unless asked; a favourite without answer stays (version unknown)
        if (!sd.compatible && !mShowIncompatible && !sd.version.empty())
            continue;

        std::string name = sd.queryData.GetName();
        if (name.empty()) name = "(unnamed)";
        if (sd.favorite) name = "* " + name;
        std::string version = sd.version.empty() ? "?" : sd.version;
        if (!sd.version.empty() && !sd.compatible)
            version = "[" + version + "]";
        std::string players = std::to_string(sd.queryData.GetPlayers())
                            + "/" + std::to_string(sd.queryData.GetMaxPlayers());
        std::string ping  = (sd.ping >= 0) ? std::to_string(sd.ping) + "ms" : "---";
        std::string gmode = sd.queryData.GetGameMode();

        // Truncate name to name column width; pad to align the other columns
        if (name.size() > NAME_WIDTH) name = name.substr(0, NAME_WIDTH - 3) + "...";
        std::string label = padRight(name, NAME_WIDTH) + padRight(version, VERSION_WIDTH)
            + padRight(players, PLAYERS_WIDTH) + padRight(ping, PING_WIDTH) + gmode;

        mServerList->addItem(label, i);
    }

    // Restore selection if same server still in list
    if (prevRealIndex != MyGUI::ITEM_NONE)
    {
        for (size_t r = 0; r < mServerList->getItemCount(); ++r)
        {
            size_t* d = mServerList->getItemDataAt<size_t>(r, false);
            if (d && *d == prevRealIndex)
            {
                mServerList->setIndexSelected(r);
                break;
            }
        }
    }

    updateStatus();

    // Dynamically align column headers/details to actual column pixel positions.
    const std::string fontName = "MonoFont";
    const int listContentX = mServerList->getAbsoluteLeft() + 5; // Client x=3 + BasisSkin offset x=2

    const int nameColPx    = measureTextPx(padRight("", NAME_WIDTH), fontName);
    const int versionColPx = measureTextPx(padRight("", VERSION_WIDTH), fontName);
    const int playersColPx = measureTextPx(padRight("", PLAYERS_WIDTH), fontName);
    const int pingColPx    = measureTextPx(padRight("", PING_WIDTH), fontName);

    // Window-relative x for each column (subtract window left)
    int winLeft = mMainWidget->getAbsoluteLeft();
    int xVersion  = listContentX - winLeft + nameColPx;
    int xPlayers  = xVersion + versionColPx;
    int xPing     = xPlayers + playersColPx;
    int xGamemode = xPing    + pingColPx;

    const int listRight = mServerList->getAbsoluteLeft() + mServerList->getWidth() - winLeft;

    auto repos = [](MyGUI::TextBox* w, int x, int width) {
        MyGUI::IntCoord c = w->getCoord();
        w->setCoord(x, c.top, width, c.height);
    };

    repos(mColHeaderVersion,  xVersion,  xPlayers  - xVersion  - 2);
    repos(mColHeaderPlayers,  xPlayers,  xPing     - xPlayers  - 2);
    repos(mColHeaderPing,     xPing,     xGamemode - xPing     - 2);
    repos(mColHeaderGamemode, xGamemode, listRight - xGamemode);
    repos(mServerPlayers,     xPlayers,  xPing     - xPlayers  - 2);
    repos(mServerPing,        xPing,     xGamemode - xPing     - 2);
    repos(mServerGamemode,    xGamemode, listRight - xGamemode);
    // Widen ServerName to reach the version column
    {
        MyGUI::IntCoord c = mServerName->getCoord();
        mServerName->setCoord(c.left, c.top, xPlayers - c.left - 2, c.height);
    }
}

void GUIServerBrowser::updateDetails(size_t index)
{
    if (index >= mServers.size())
        return;

    const BrowserServerEntry& sd = mServers[index];

    mServerName->setCaption(sd.queryData.GetName() + std::string(sd.version.empty() ? "" : "  (TES3MP " + sd.version + ")"));

    std::string players = std::to_string(sd.queryData.GetPlayers())
                        + " / " + std::to_string(sd.queryData.GetMaxPlayers());
    mServerPlayers->setCaption(players);
    mServerGamemode->setCaption(sd.queryData.GetGameMode());

    std::string pingStr = (sd.ping >= 0) ? std::to_string(sd.ping) + " ms" : "---";
    mServerPing->setCaption(pingStr);

    mPlayerList->removeAllItems();
    for (const auto& player : sd.queryData.players)
        mPlayerList->addItem(player);

    mEditAddress->setCaption(sd.addr);
    mButtonConnect->setEnabled(true);
}

void GUIServerBrowser::onServerSelected(MyGUI::ListBox* /*sender*/, size_t index)
{
    if (index == MyGUI::ITEM_NONE)
    {
        mButtonConnect->setEnabled(false);
        return;
    }
    // Item data (col 0) holds the original mServers index
    size_t* dataPtr = mServerList->getItemDataAt<size_t>(index, false);
    size_t realIndex = dataPtr ? *dataPtr : index;
    updateDetails(realIndex);
}

void GUIServerBrowser::onRefreshClicked(MyGUI::Widget* /*sender*/)
{
    mError.clear();
    refresh();
}

void GUIServerBrowser::onConnectClicked(MyGUI::Widget* /*sender*/)
{
    std::string addr = mEditAddress->getCaption().asUTF8();
    if (addr.empty())
        return;
    doConnect(addr);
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

void GUIServerBrowser::onAddFavoriteClicked(MyGUI::Widget* /*sender*/)
{
    addFavorite(mEditAddress->getCaption().asUTF8());
}

void GUIServerBrowser::onRemoveFavoriteClicked(MyGUI::Widget* /*sender*/)
{
    removeFavorite(mEditAddress->getCaption().asUTF8());
}

void GUIServerBrowser::onFilterClicked(MyGUI::Widget* /*sender*/)
{
    setShowIncompatible(!mShowIncompatible);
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
    if (std::find(mFavorites.begin(), mFavorites.end(), addr) == mFavorites.end())
        mFavorites.push_back(addr);
    savePreferences();
    mError.clear();
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: favourite added %s", addr.c_str());
    for (BrowserServerEntry& sd : mServers)
        sd.favorite = std::find(mFavorites.begin(), mFavorites.end(), sd.addr) != mFavorites.end();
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
    for (BrowserServerEntry& sd : mServers)
        sd.favorite = std::find(mFavorites.begin(), mFavorites.end(), sd.addr) != mFavorites.end();
    populateList();
    refresh();
    return true;
}

void GUIServerBrowser::setShowIncompatible(bool show)
{
    mShowIncompatible = show;
    mButtonFilter->setCaption(show ? "Incompatible: shown" : "Incompatible: hidden");
    if (!mServers.empty())
        populateList();
}

std::string GUIServerBrowser::describe() const
{
    std::ostringstream out;
    out << "visible=" << (isVisible() ? 1 : 0)
        << " mainmenu=" << (MWBase::Environment::get().getWindowManager()->containsMode(MWGui::GM_MainMenu) ? 1 : 0)
        << " querying=" << (mQueryRunning ? 1 : 0) << " incompatible=" << (mShowIncompatible ? "shown" : "hidden")
        << " listed=" << mServerList->getItemCount() << "/" << mServers.size() << " favorites=";
    for (size_t i = 0; i < mFavorites.size(); ++i)
        out << (i ? "," : "") << mFavorites[i];
    out << " status=\"" << mStatusLabel->getCaption().asUTF8() << "\"";
    for (size_t r = 0; r < mServerList->getItemCount(); ++r)
    {
        const size_t* index = mServerList->getItemDataAt<size_t>(r, false);
        if (index == nullptr || *index >= mServers.size())
            continue;
        const BrowserServerEntry& sd = mServers[*index];
        out << " | " << sd.addr << " name=\"" << sd.queryData.GetName() << "\" version=" << (sd.version.empty() ? "?" : sd.version)
            << " protocol=" << sd.protocol << " compatible=" << (sd.compatible ? 1 : 0) << " favorite=" << (sd.favorite ? 1 : 0)
            << " max=" << sd.queryData.GetMaxPlayers();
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

void GUIServerBrowser::startPingRefresh()
{
    if (mQueryRunning)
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

    mQueryRunning = true;
    std::thread([this, targets]() {
        auto pings = MasterQuery::pingServers(targets);
        {
            std::lock_guard<std::mutex> lock(mServersMutex);
            mPendingPings = std::move(pings);
        }
        mPingDone = true;
        mQueryRunning = false;
    }).detach();
}

void GUIServerBrowser::onFrame(float dt)
{
    // P176: recentred when the game window size changes
    const MyGUI::IntSize viewSize = MyGUI::RenderManager::getInstance().getViewSize();
    if (viewSize != mViewSize)
    {
        mViewSize = viewSize;
        center();
        if (!mServers.empty())
            populateList(); // column headers follow the list
    }

    if (mQueryDone)
    {
        mQueryDone = false;
        mPingTimer = 0.f;
        {
            std::lock_guard<std::mutex> lock(mServersMutex);
            mServers = std::move(mPendingServers);
            mPendingServers.clear();
        }
        populateList();
    }

    if (mPingDone)
    {
        mPingDone = false;
        {
            std::lock_guard<std::mutex> lock(mServersMutex);
            for (auto& s : mServers)
            {
                auto it = mPendingPings.find(s.addr);
                if (it != mPendingPings.end())
                    s.ping = it->second;
            }
            mPendingPings.clear();
        }
        populateList();
    }

    if (mRefreshPending && !mQueryRunning)
    {
        mRefreshPending = false;
        refresh();
    }

    if (!mServers.empty() && !mQueryRunning)
    {
        mPingTimer += dt;
        if (mPingTimer >= 5.f)
        {
            mPingTimer = 0.f;
            startPingRefresh();
        }
    }
}
