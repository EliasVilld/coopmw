#include "ServerBrowserWindow.hpp"

#include "Localization.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <numeric>
#include <set>
#include <sstream>

#include <MyGUI_Gui.h>
#include <MyGUI_InputManager.h>
#include <MyGUI_LanguageManager.h>
#include <MyGUI_RenderManager.h>
#include <MyGUI_TextBox.h>
#include <MyGUI_EditBox.h>

#include <RakSleep.h>

#include <components/misc/strings/algorithm.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/Version.hpp>
#include <components/openmw-mp/VersionCheck.hpp>

#include "apps/openmw/mwbase/environment.hpp"
#include "apps/openmw/mwbase/windowmanager.hpp"
#include "apps/openmw/mwbase/statemanager.hpp"
#include "apps/openmw/mwgui/mode.hpp"

#include "../Main.hpp"
#include "../CharacterRegistry.hpp"
#include "../ServerPasswords.hpp"
#include "../GuiController.hpp"
#include "../Networking.hpp"
#include "../LocalSystem.hpp"
#include "../BackgroundTasks.hpp"
#include "../MasterQuery.hpp"
#include "../ClientExtension.hpp"
#include "../ClientSettings.hpp"

using namespace mwmp;
using namespace mwmp::gui;

// server of the last connection attempt, kept while the browser is destroyed during the connection; a wrong
// password refusal read when the browser comes back asks its password again
static std::string sLastJoinAddr;
// its known character, played without the Character window (Continue, My characters); empty otherwise
static std::string sLastPlayedAccount;
// servers that refused a wrong password, asked first while the list is empty (browser recreated) or unlisted
static std::set<std::string> sPasswordRefused;
// server whose password is to be kept (check box of the password window), still checked when asked again
static std::string sRememberPasswordAddr;
// list of the browser last closed, shown by the next one (back from a game) until it receives its own
static struct
{
    std::vector<ServerEntry> servers;
    std::string master;
    std::string selected;
    std::string updatedAt;
    std::map<std::string, int> modCounts;
    std::map<std::string, std::string> languages;
} sListCache;

static std::string oneLine(std::string text)
{
    std::replace(text.begin(), text.end(), '\n', ' ');
    return text;
}

// answer of our servers to an unconnected ping:
// "TES3MP|<version>|<protocol>[|<maxPlayers>|<passworded>|<name>]" (the last three in newer servers)
// "TES3MP|<version>|<protocol>|<maxPlayers>|<passworded>|<players>|<descriptionLength>|<description>|<name>"
struct PingAnswer
{
    std::string version;
    int protocol = -1;
    int maxPlayers = -1;
    int passworded = -1;
    int players = -1;
    std::string description;
    std::string name;
};

static bool allDigits(const std::string& text)
{
    return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
}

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
        // players and description (its length first: it may hold '|'), then the name
        const std::size_t bar1 = text.find('|', start);
        const std::size_t bar2 = bar1 == std::string::npos ? std::string::npos : text.find('|', bar1 + 1);
        if (bar2 != std::string::npos && allDigits(text.substr(start, bar1 - start))
            && allDigits(text.substr(bar1 + 1, bar2 - bar1 - 1)))
        {
            const std::size_t length = std::strtoul(text.substr(bar1 + 1, bar2 - bar1 - 1).c_str(), nullptr, 10);
            const std::size_t end = bar2 + 1 + length;
            if (end < text.size() && text[end] == '|')
            {
                answer.players = std::atoi(text.substr(start, bar1 - start).c_str());
                answer.description = text.substr(bar2 + 1, length);
                answer.name = text.substr(end + 1);
            }
        }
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


// the same server by the IP address of its host name
static std::string resolvedAddress(const std::string& addr, const std::string& ip)
{
    return ip + addr.substr(addr.rfind(':'));
}

// the password known for this server, also when it was joined by its IP address and now by its name
static std::string knownServerPassword(const std::string& addr, const std::string& ip)
{
    const std::string password = ServerPasswords::find(addr);
    return password.empty() ? ServerPasswords::find(resolvedAddress(addr, ip)) : password;
}

// colours of the compatibility (version cell of the list, line of the card)
// local time "HH:MM" of the last list received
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

// one format for every server, never decorated: "0.9.0", "0.8.1", "?" (no answer)
static std::string shownVersion(const ServerEntry& sd)
{
    return sd.version.empty() ? "?" : sd.version;
}

static const char* tabName(ServerBrowserWindow::Tab tab)
{
    switch (tab)
    {
        case ServerBrowserWindow::Tab::Favorites: return "favorites";
        case ServerBrowserWindow::Tab::Direct: return "direct";
        default: return "internet";
    }
}

// Columns of the server list (Tes3mpRowList, which sorts them); the name takes the room left; players are sorted
// descending first (most players on top)
// favourite and password shown by an icon, in narrow columns without a header; version, players and ping
// narrowed to their longest text, the rest for the name
static const std::vector<Tes3mpRowList::Column> COLUMNS = {
    { "favorite", "", 22, MyGUI::Align::Left, true, false },
    { "name", "BrowserColumnName", 0 },
    { "password", "", 22, MyGUI::Align::Left, true, false },
    { "version", "BrowserColumnVersion", 82, MyGUI::Align::Left, true, true, true }, // warning icon or its room
    { "players", "BrowserColumnPlayers", 88, MyGUI::Align::Left, false },
    { "ping", "BrowserColumnPing", 78 },
    { "mode", "BrowserColumnMode", 100 },
};
enum ColumnIndex { COL_FAVORITE, COL_NAME, COL_PASSWORD, COL_VERSION, COL_PLAYERS, COL_PING, COL_MODE };

// Columns of the recent servers of Direct connect, newest first (not sortable)
static const std::vector<Tes3mpRowList::Column> RECENT_COLUMNS = {
    { "address", "BrowserColumnAddress", 300, MyGUI::Align::Left, true, false },
    { "name", "BrowserColumnName", 0, MyGUI::Align::Left, true, false },
};
static const size_t MAX_RECENT = 5;

// icons (files/data/textures/tes3mp); the ping cell: pingCell (Widgets)
static const char* ICON_FAVORITE = "textures/tes3mp/favourite.png";
static const char* ICON_PASSWORD = "textures/tes3mp/lock.png";
static const char* ICON_WARNING = "textures/tes3mp/warning.png";
static bool isFull(const ServerEntry& sd)
{
    return sd.queryData.GetMaxPlayers() > 0 && sd.queryData.GetPlayers() >= sd.queryData.GetMaxPlayers();
}

static std::string iconName(const std::string& path)
{
    const std::size_t slash = path.rfind('/');
    const std::size_t dot = path.rfind('.');
    return path.substr(slash + 1, dot - slash - 1);
}

ServerBrowserWindow::ServerBrowserWindow()
    : WindowModal("tes3mp_server_browser.layout")
    , mPing(std::make_shared<PingState>())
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
    getWidget(mCardModded,           "CardModded");
    getWidget(mCardLanguage,         "CardLanguage");
    getWidget(mCardDescription,      "CardDescription");
    getWidget(mEmptyLabel,           "EmptyLabel");
    mCardPlayersColour = mCardPlayers->getTextColour();
    // Description under the name, smaller and dimmer than the other lines
    const MyGUI::Colour sand = mCardDescription->getTextColour();
    mCardDescription->setTextColour(MyGUI::Colour(sand.red * 0.75f, sand.green * 0.75f, sand.blue * 0.75f, sand.alpha));
    // 2 px under the name (14 px with the default font size of 16), following the player's font size setting
    mCardDescription->setFontHeight(std::max(10, mCardName->getFontHeight() - 2));
    getWidget(mEditHost,             "EditHost");
    getWidget(mEditPort,             "EditPort");
    getWidget(mButtonDirectTest,     "ButtonDirectTest");
    getWidget(mTestTitle,            "TestTitle");
    getWidget(mTestVersion,          "TestVersion");
    getWidget(mTestCompat,           "TestCompat");
    getWidget(mTestPlayers,          "TestPlayers");
    getWidget(mTestPassword,         "TestPassword");
    getWidget(mTestPing,             "TestPing");
    getWidget(mButtonTestDetails,    "ButtonTestDetails");
    getWidget(mRecentList,           "RecentList");
    getWidget(mRecentEmpty,          "RecentEmpty");
    getWidget(mButtonRefresh,        "ButtonRefresh");
    getWidget(mButtonJoin,           "ButtonJoin");
    getWidget(mButtonCancel,         "ButtonCancel");
    getWidget(mButtonFavorite,       "ButtonFavorite");
    getWidget(mButtonDetails,        "ButtonDetails");
    getWidget(mCardCharacters,       "CardCharacters");
    // the card's links, before anything shows a server
    mLinkDialog = std::make_unique<gui::PromptDialog>();
    mLinkDialog->setFrameOwner([this](float dt) { onFrame(dt); });
    mCardLinks = std::make_unique<gui::LinkRows>(mCard, *mLinkDialog);
    getWidget(mButtonDirectJoin,     "ButtonDirectJoin");
    getWidget(mButtonDirectFavorite, "ButtonDirectFavorite");
    getWidget(mFilterCheck,          "FilterCheck");
    getWidget(mStatusLabel,          "StatusLabel");
    // a font larger than the layout's (font size setting) spreads the lines of the card (22 px a line drawn for a
    // 16 px font); the buttons keep the bottom. The UI scale setting changes the view, which fitToScreen follows.
    const float spread = std::max(1.f, (defaultFontHeight() + 6) / 22.f);
    if (spread > 1.f)
    {
        for (size_t i = 0; i < mCard->getChildCount(); ++i)
        {
            MyGUI::Widget* child = mCard->getChildAt(i);
            if (child == mButtonJoin || child == mButtonFavorite || child == mButtonDetails)
                continue;
            const MyGUI::IntCoord coord = child->getCoord();
            child->setCoord(coord.left, static_cast<int>(coord.top * spread), coord.width,
                static_cast<int>(coord.height * spread));
        }
    }

    mTabs->eventTabChangeSelect += MyGUI::newDelegate(this, &ServerBrowserWindow::onTabChanged);
    mServerList->setDefaultSort("name", true); // alphabetical at first
    mServerList->setColumns(COLUMNS);
    mServerList->eventSelectionChanged += MyGUI::newDelegate(this, &ServerBrowserWindow::onSelectionChanged);
    mServerList->eventRowActivated += MyGUI::newDelegate(this, &ServerBrowserWindow::onRowActivated);
    mServerList->eventSortChanged += MyGUI::newDelegate(this, &ServerBrowserWindow::onSortChanged);
    mServerList->eventUnhandledKey += MyGUI::newDelegate(this, &ServerBrowserWindow::onUnhandledKey);

    mButtonRefresh->eventMouseButtonClick        += MyGUI::newDelegate(this, &ServerBrowserWindow::onRefreshClicked);
    mButtonJoin->eventMouseButtonClick           += MyGUI::newDelegate(this, &ServerBrowserWindow::onJoinClicked);
    mButtonCancel->eventMouseButtonClick         += MyGUI::newDelegate(this, &ServerBrowserWindow::onCancelClicked);
    mButtonFavorite->eventMouseButtonClick       += MyGUI::newDelegate(this, &ServerBrowserWindow::onFavoriteClicked);
    mButtonDetails->eventMouseButtonClick        += MyGUI::newDelegate(this, &ServerBrowserWindow::onDetailsClicked);
    mButtonDirectJoin->eventMouseButtonClick     += MyGUI::newDelegate(this, &ServerBrowserWindow::onDirectJoinClicked);
    mButtonDirectFavorite->eventMouseButtonClick += MyGUI::newDelegate(this, &ServerBrowserWindow::onDirectFavoriteClicked);
    mFilterCheck->eventCheckChanged              += MyGUI::newDelegate(this, &ServerBrowserWindow::onFilterChanged);
    mButtonDirectTest->eventMouseButtonClick     += MyGUI::newDelegate(this, &ServerBrowserWindow::onDirectTestClicked);
    mButtonTestDetails->eventMouseButtonClick    += MyGUI::newDelegate(this, &ServerBrowserWindow::onTestDetailsClicked);
    for (MyGUI::EditBox* edit : { mEditHost, mEditPort })
    {
        edit->eventEditSelectAccept += MyGUI::newDelegate(this, &ServerBrowserWindow::onDirectEditAccept);
        edit->eventEditTextChange   += MyGUI::newDelegate(this, &ServerBrowserWindow::onDirectEditChanged);
    }
    mEditPort->setMaxTextLength(5);
    mRecentList->setColumns(RECENT_COLUMNS);
    mRecentList->eventSelectionChanged += MyGUI::newDelegate(this, &ServerBrowserWindow::onRecentSelected);
    mRecentList->eventRowActivated     += MyGUI::newDelegate(this, &ServerBrowserWindow::onRecentActivated);
    // Test and Join in a row, Add to favourites beside the tested server's Details, widths following the captions
    alignButtonsLeft(mButtonDirectTest->getLeft(), mButtonDirectTest->getBottom(), { mButtonDirectTest, mButtonDirectJoin });
    alignButtonsLeft(mButtonTestDetails->getLeft(), mButtonTestDetails->getBottom(),
        { mButtonTestDetails, mButtonDirectFavorite });
    // Refresh, then Back at its left, resting on the bottom margin; the filter centred on their row
    const MyGUI::IntCoord client = mMainWidget->getClientCoord();
    alignButtonsRight(client.width - WINDOW_PADDING, client.height - WINDOW_PADDING, { mButtonRefresh, mButtonCancel });
    mFilterCheck->setPosition(
        WINDOW_PADDING, mButtonRefresh->getTop() + (mButtonRefresh->getHeight() - mFilterCheck->getHeight()) / 2);
    mStatusLabel->setPosition(WINDOW_PADDING, mButtonRefresh->getTop() - WIDGET_SPACING - mStatusLabel->getHeight());
    // the tabs reach the status line (the buttons' height follows the font); their panels stretch with them
    mTabs->setSize(mTabs->getWidth(), mStatusLabel->getTop() - WIDGET_SPACING - mTabs->getTop());

    loadPreferences();
    // the last server joined, else the one of the settings
    if (!mRecent.empty())
        setDirectAddress(mRecent.front());
    else
        setDirectAddress(ClientSettings::getString("General", "destinationAddress", "localhost") + ":"
            + std::to_string(ClientSettings::getInt("General", "port", 25565)));
    populateRecent();
    updateDirectTest();
    setShowIncompatible(mShowIncompatible);
    selectTab(Tab::Internet);

    mConnectDialog = std::make_unique<gui::PromptDialog>();
    mConnectDialog->setFrameOwner([this](float dt) { onFrame(dt); });
    mCharacterDialog = std::make_unique<gui::CharacterDialog>();
    mCharacterDialog->setFrameOwner([this](float dt) { onFrame(dt); });
    mDetailsWindow = std::make_unique<gui::ServerDetailsWindow>();
    mDetailsWindow->setFrameOwner([this](float dt) { onFrame(dt); });
    mRequiredModsDialog = std::make_unique<gui::RequiredModsDialog>();
    mRequiredModsDialog->setFrameOwner([this](float dt) { onFrame(dt); });

    // the reason of a refusal or of a disconnection that brought the player back here
    const std::string lastErr = Main::get().getNetworking()->getLastError();
    if (!lastErr.empty())
    {
        Main::get().getNetworking()->setLastError("");
        reportError(lastErr);
    }

    // the list of the previous browser, until the new one is received
    mServers = sListCache.servers;
    mListMaster = sListCache.master;
    mSelectedAddr = sListCache.selected;
    mUpdatedAt = sListCache.updatedAt;
    mModCounts = sListCache.modCounts;
    mLanguages = sListCache.languages;
    for (const auto& [addr, count] : mModCounts)
        mModCountsAsked.insert(addr);
    populateList();

    startQuery();
}

ServerBrowserWindow::~ServerBrowserWindow()
{
    sListCache = { mServers, mListMaster, mSelectedAddr, mUpdatedAt, mModCounts, mLanguages };
    mPing->closed = true; // a ping thread still running keeps the shared state alive and writes nothing here
    if (mConnectDialog)
        mConnectDialog->close();
    if (mCharacterDialog)
        mCharacterDialog->close();
    if (mDetailsWindow)
        mDetailsWindow->close();
    if (mRequiredModsDialog)
        mRequiredModsDialog->close();
}

void ServerBrowserWindow::onOpen()
{
    WindowModal::onOpen();
    updateDetails(); // the characters known here may have changed meanwhile (signed in, forgotten)
    // arrows and Enter act on the server list
    MyGUI::InputManager::getInstance().setKeyFocusWidget(mServerList);
    // an error read while the browser was hidden (created, or back from a refusal) is shown over it now
    if (!mPendingReport.empty())
    {
        const std::string error = mPendingReport;
        mPendingReport.clear();
        reportError(error, false); // status line already set
    }
}
void ServerBrowserWindow::loadPreferences()
{
    std::ifstream file(ClientSettings::folder() / "mwnet-browser.cfg");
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
        else if (line.rfind("recent=", 0) == 0)
        {
            const std::string addr = line.substr(7);
            std::string host;
            unsigned short port;
            if (splitAddress(addr, host, port) && mRecent.size() < MAX_RECENT
                && std::find(mRecent.begin(), mRecent.end(), addr) == mRecent.end())
                mRecent.push_back(addr);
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

void ServerBrowserWindow::savePreferences() const
{
    const std::filesystem::path path = ClientSettings::folder() / "mwnet-browser.cfg";
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    std::ofstream file(path, std::ios::trunc);
    if (!file)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "Server browser: cannot write %s", path.string().c_str());
        return;
    }
    file << "# CoopMW server browser: favourite and recent servers, sort and filter\n";
    file << "showIncompatible=" << (mShowIncompatible ? 1 : 0) << "\n";
    file << "sort=" << sortText() << "\n";
    for (const std::string& addr : mFavorites)
        file << "favorite=" << addr << "\n";
    for (const std::string& addr : mRecent)
        file << "recent=" << addr << "\n";
}


void ServerBrowserWindow::showError(const std::string& error)
{
    mError = oneLine(error);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: %s", mError.c_str());
    updateStatus();
}

// a stable code per kind of connection error, for support ("MWN-1xx"), read from the reason
// (the refusal packet keeps its frozen format: the code is the client's); 100: any other
struct ConnectionErrorKind
{
    int code;
    const char* match;
    const char* title; // l10n key of a short title, in the window title after the code
};
static const ConnectionErrorKind CONNECTION_ERRORS[] = {
    { 101, "Connection failed", "ErrorUnreachable" },
    { 101, "No answer from the server", "ErrorUnreachable" },
    { 101, "Connection attempt failed", "ErrorUnreachable" },
    { 102, "The server is full", "ErrorServerFull" },
    { 103, "Version mismatch", "ErrorVersionMismatch" },
    { 103, "Network protocol mismatch", "ErrorVersionMismatch" },
    { 104, "not a CoopMW server", "ErrorNotCoopServer" },
    { 105, VersionCheck::REFUSAL_WRONG_PASSWORD, "ErrorWrongPassword" },
    { 106, "connected too recently", "ErrorTooFast" },
    { 107, "banned from this server", "ErrorBanned" },
    { 112, Networking::GAME_LANGUAGE_REFUSAL, "ErrorGameLanguage" },
    { 108, Networking::DATA_FILES_REFUSAL, "ErrorDataFiles" },
    { 108, "Plugin not found", "ErrorDataFiles" },
    { 108, "client-only mods", "ErrorClientOnlyMods" },
    { 111, Networking::REQUIRED_MODS_REFUSAL, "ErrorRequiredMods" },
    { 109, "Disconnected during connection attempt", "ErrorRefused" },
    { 109, "The server refused the connection", "ErrorRefused" },
    // the character refused by the server scripts, before the world
    { 110, "No character named", "ErrorCharacterRefused" },
    { 110, "already exists on this server", "ErrorCharacterRefused" },
    { 110, "is already in the game", "ErrorCharacterRefused" },
    { 110, "is already signing in", "ErrorCharacterRefused" },
    { 110, "is not allowed on this server", "ErrorCharacterRefused" },
    { 110, "Character names have", "ErrorCharacterRefused" },
    { 110, "cannot be loaded", "ErrorCharacterRefused" },
    { 110, "does not match the one signed in", "ErrorCharacterRefused" },
    { 110, "Wrong password", "ErrorCharacterRefused" },
    { 110, "The password could not be read", "ErrorCharacterRefused" },
    { 110, "cannot sign in a character", "ErrorCharacterRefused" },
    { 110, Networking::ACCOUNT_LIMIT_REFUSAL, "ErrorCharacterRefused" },
    // from the game
    { 113, VersionCheck::REFUSAL_KICKED, "ErrorDisconnected" },
    { 113, VersionCheck::REFUSAL_STOPPING, "ErrorDisconnected" },
    { 113, Networking::SERVER_CLOSED, "ErrorDisconnected" },
    { 113, Networking::SERVER_LOST, "ErrorDisconnected" },
};

static const ConnectionErrorKind& connectionErrorKind(const std::string& error)
{
    static const ConnectionErrorKind OTHER { 100, "", "ErrorOther" };
    for (const ConnectionErrorKind& kind : CONNECTION_ERRORS)
        if (error.find(kind.match) != std::string::npos)
            return kind;
    return OTHER;
}

static std::string connectionErrorCode(const std::string& error)
{
    return "MWN-" + std::to_string(connectionErrorKind(error).code);
}

// one sentence per line in the window ("A. B" -> "A.\nB", "(...), your" -> "(...),\nyour")
static std::string readableError(std::string text)
{
    std::replace(text.begin(), text.end(), '\n', ' ');
    std::string out;
    for (size_t i = 0; i < text.size(); ++i)
    {
        out += text[i];
        const bool sentence = (text[i] == '.' || text[i] == '!') && i + 1 < text.size() && text[i + 1] == ' ';
        const bool clause = text[i] == ',' && i > 0 && text[i - 1] == ')' && i + 1 < text.size() && text[i + 1] == ' ';
        if (sentence || clause)
        {
            out += '\n';
            ++i; // the space
        }
    }
    return out;
}

static bool isDataFilesRefusal(const std::string& error)
{
    return error.rfind(Networking::DATA_FILES_REFUSAL, 0) == 0;
}

static bool isGameLanguageRefusal(const std::string& error)
{
    return error.rfind(Networking::GAME_LANGUAGE_REFUSAL, 0) == 0;
}

// The data files that differ from the server's, one per line (the whole list is in the log)
static std::string describeDataFiles(const DataFilesRefusal& refusal)
{
    constexpr size_t MAX_SHOWN = 10;
    std::string text = tr("DataFilesRefusal");
    bool modChoice = false; // a file the player can tick or untick, not another version of it
    for (const DataFileProblem& problem : refusal.problems)
        modChoice = modChoice || problem.kind != DataFileProblem::Kind::Different;
    for (size_t i = 0; i < refusal.problems.size() && i < MAX_SHOWN; ++i)
    {
        const DataFileProblem& problem = refusal.problems[i];
        const char* key = "DataFileOrder";
        if (problem.kind == DataFileProblem::Kind::Missing)
            key = "DataFileMissing";
        else if (problem.kind == DataFileProblem::Kind::Extra)
            key = "DataFileExtra";
        else if (problem.kind == DataFileProblem::Kind::Different)
            key = "DataFileDifferent";
        text += "\n" + tr(key, { { "file", problem.file } });
    }
    if (refusal.problems.size() > MAX_SHOWN)
        text += "\n" + tr("DataFilesMore", { { "count", static_cast<int>(refusal.problems.size() - MAX_SHOWN) } });
    if (modChoice)
        text += "\n\n" + tr("DataFilesHint");
    return text;
}

// After an error: the version announced by the server, and "."
static const char* const SERVER_ANNOUNCES = " The server announces version ";

// Errors of the client without arguments, and their l10n keys
static const std::pair<const char*, const char*> FIXED_ERRORS[] = {
    { Networking::NO_SIGN_IN_ANSWER, "ErrorNoSignInAnswer" },
    { Networking::DISCONNECTED_WHILE_CONNECTING, "ErrorDisconnectedWhileConnecting" },
    { Networking::SERVER_REFUSED, "ErrorServerRefusedConnection" },
    { VersionCheck::REFUSAL_WRONG_PASSWORD, "ErrorWrongServerPassword" },
    { "Connection failed. Check the address and try again.", "ErrorCheckAddress" },
    { "The server is full.", "ErrorServerIsFull" },
    { "Connection attempt failed.", "ErrorAttemptFailed" },
    { "No answer from the server.", "ErrorNoAnswer" },
    { "Connection lost during connection attempt.", "ErrorLostWhileConnecting" },
    { "The server still holds the previous connection of this client. Try again.", "ErrorPreviousConnection" },
    { "Connection refused: this address connected too recently. Try again in a few seconds.", "ErrorTooRecent" },
    { "Connection failed. The server may be offline or a firewall is blocking the connection.", "ErrorConnectionFailed" },
    { "Network protocol mismatch! Make sure your client is on the same version as the server.", "ErrorNetworkProtocol" },
    { VersionCheck::REFUSAL_BANNED, "ErrorYouAreBanned" },
    { VersionCheck::REFUSAL_KICKED, "ErrorYouAreKicked" },
    { VersionCheck::REFUSAL_STOPPING, "ErrorServerStopping" },
    { Networking::SERVER_CLOSED, "ErrorServerClosed" },
    { Networking::SERVER_LOST, "ErrorServerLost" },
    // the server's own scripts
    { "Wrong password.", "CharacterErrorPassword" },
    { "Wrong password, too many attempts.", "CharacterErrorAttempts" },
    { "The password could not be read. Type it again.", "CharacterErrorUnread" },
    { "Character names have 1 to 31 characters.", "CharacterErrorNameLength" },
    { "Character names have 1 to 35 characters.", "CharacterErrorNameLength" },
};

// The refusals of a character written by the server's own scripts; what stands between the two texts is its name
struct CharacterRefusal
{
    const char* head;
    const char* tail;
    const char* key;
};
static const CharacterRefusal CHARACTER_REFUSALS[] = {
    { "No character named ", " on this server.", "CharacterErrorNotFound" },
    { "A character named ", " already exists on this server.", "CharacterErrorExists" },
    { "The name ", " is not allowed on this server.", "CharacterErrorNameRefused" },
    { "The character ", " cannot be loaded.", "CharacterErrorNotLoaded" },
    { "The character ", " cannot be loaded. Try again.", "CharacterErrorNotLoaded" },
    { "", " is already in the game.", "CharacterErrorInGame" },
    { "", " is already signing in.", "CharacterErrorSigningIn" },
    { "", " is banned from this server.", "CharacterErrorBanned" },
};

// A connection error in the player's language: the errors made by the client are translated here (their English
// text stays the one logged and read by connectionErrorKind); a reason the client does not know is shown as the server wrote it
static std::string shownError(const std::string& error)
{
    auto startsWith = [&error](const char* head) { return error.rfind(head, 0) == 0; };
    const size_t announces = error.rfind(SERVER_ANNOUNCES);
    if (announces != std::string::npos)
    {
        const size_t version = announces + std::strlen(SERVER_ANNOUNCES);
        return shownError(error.substr(0, announces)) + " "
            + tr("ErrorServerAnnounces", { { "version", error.substr(version, error.size() - version - 1) } });
    }
    if (startsWith(Networking::REQUIRED_MODS_REFUSAL))
    {
        const Networking* networking = Main::get().getNetworking();
        const std::string text = networking == nullptr ? std::string()
            : gui::describeRequiredModsRefusal(networking->getRequiredMods(), networking->getRequiredModProblems());
        return text.empty() ? tr("RequiredModsRefusal") + error.substr(std::strlen(Networking::REQUIRED_MODS_REFUSAL))
                            : text;
    }
    const size_t clientOnly = std::strlen(Networking::CLIENT_ONLY_MODS_REFUSAL);
    if (startsWith(Networking::CLIENT_ONLY_MODS_REFUSAL) && error.size() >= clientOnly + 2)
        return tr("ClientOnlyModsRefusal", { { "mods", error.substr(clientOnly, error.size() - clientOnly - 2) } });
    if (startsWith(Networking::ACCOUNT_LIMIT_REFUSAL))
    {
        const size_t head = std::strlen(Networking::ACCOUNT_LIMIT_REFUSAL);
        const size_t end = error.find(')', head);
        return tr("ErrorAccountLimit", { { "limit", error.substr(head, end == std::string::npos ? end : end - head) } });
    }
    const Networking* networking = Main::get().getNetworking();
    if (networking != nullptr && isGameLanguageRefusal(error)
        && networking->getDataFilesRefusal().isLanguage())
    {
        const DataFilesRefusal& refusal = networking->getDataFilesRefusal();
        return tr("GameLanguageRefusal",
            { { "server", tr(DataFilesCheck::languageKey(refusal.serverLanguage)) },
                { "client", tr(DataFilesCheck::languageKey(refusal.clientLanguage)) } });
    }
    if (networking != nullptr && isDataFilesRefusal(error) && !networking->getDataFilesRefusal().problems.empty())
        return describeDataFiles(networking->getDataFilesRefusal());
    if (startsWith(Networking::VERSION_REFUSAL))
    {
        const size_t server = std::strlen(Networking::VERSION_REFUSAL);
        const size_t middle = error.find(Networking::VERSION_REFUSAL_CLIENT, server);
        const size_t end = error.rfind(Networking::VERSION_REFUSAL_END);
        if (middle != std::string::npos && end != std::string::npos && end > middle)
        {
            const size_t client = middle + std::strlen(Networking::VERSION_REFUSAL_CLIENT);
            return tr("ErrorVersionsDiffer",
                { { "server", error.substr(server, middle - server) }, { "client", error.substr(client, end - client) } });
        }
    }
    const size_t unknownVersion = std::strlen(Networking::VERSION_UNKNOWN_REFUSAL);
    if (startsWith(Networking::VERSION_UNKNOWN_REFUSAL) && error.size() >= unknownVersion + 2)
        return tr("ErrorVersionRefused", { { "client", error.substr(unknownVersion, error.size() - unknownVersion - 2) } });
    const size_t notCoop = std::strlen(Networking::NOT_COOP_SERVER_REFUSAL);
    if (startsWith(Networking::NOT_COOP_SERVER_REFUSAL) && error.size() > notCoop)
        return tr("ErrorNotCoopServerMessage", { { "client", error.substr(notCoop, error.size() - notCoop - 1) } });
    const std::string fixed = error.substr(0, error.find_last_not_of('\n') + 1);
    for (const auto& [text, key] : FIXED_ERRORS)
        if (fixed == text)
            return tr(key);
    for (const CharacterRefusal& refusal : CHARACTER_REFUSALS)
    {
        const size_t head = std::strlen(refusal.head);
        const size_t tail = std::strlen(refusal.tail);
        if (fixed.size() > head + tail && startsWith(refusal.head)
            && fixed.compare(fixed.size() - tail, tail, refusal.tail) == 0)
            return tr(refusal.key, { { "name", fixed.substr(head, fixed.size() - head - tail) } });
    }
    return error;
}

// the error in full in a modal window, its summary in the status line; a wrong password is asked again
void ServerBrowserWindow::reportError(const std::string& error, bool status)
{
    const std::string code = connectionErrorCode(error);
    if (status)
        showError(code + " : " + shownError(error)); // the code first
    const bool wrongPassword = error == VersionCheck::REFUSAL_WRONG_PASSWORD;
    if (wrongPassword && !sLastJoinAddr.empty())
    {
        sPasswordRefused.insert(sLastJoinAddr);
        if (ServerPasswords::isKept(sLastJoinAddr))
            sRememberPasswordAddr = sLastJoinAddr;
        ServerPasswords::forget(sLastJoinAddr); // changed on the server
    }
    if (!isVisible())
    {
        mPendingReport = error;
        return;
    }
    mConnectErrorCode = code;
    if (showRequiredMods(code + " : " + tr(connectionErrorKind(error).title)))
        return;
    if (isDataFilesRefusal(error) && showDataFiles(code + " : " + tr(connectionErrorKind(error).title)))
        return;
    const std::string retryAddr = wrongPassword ? sLastJoinAddr : std::string();
    const std::string retryAccount = wrongPassword ? sLastPlayedAccount : std::string();
    gui::PromptDialog::Options options;
    options.title = code + " : " + tr(connectionErrorKind(error).title); // the code is in the title
    options.message = isDataFilesRefusal(error) ? shownError(error) : readableError(shownError(error));
    mConnectErrorCode = code;
    mConnectDialog->open(options, nullptr,
        [this, retryAddr, retryAccount]()
        {
            if (!retryAddr.empty() && isVisible())
                askPassword(retryAddr, retryAccount, sRememberPasswordAddr == retryAddr);
        });
    mErrorInWindow = !wrongPassword; // else still to be read while the password is asked again
}

// The server refused this client for its required mods: one row per missing file or other version, with the link
bool ServerBrowserWindow::showRequiredMods(const std::string& title)
{
    Networking* networking = Main::get().getNetworking();
    mShownModProblems = networking->getRequiredModProblems();
    if (mShownModProblems.empty())
        return false;
    networking->clearRequiredModProblems(); // shown once
    watchInstalledFiles();
    mConnectDialog->close();
    fillRequiredMods(true, title);
    LOG_MESSAGE_SIMPLE(
        TimedLog::LOG_INFO, "Server browser: required mods shown (%d)", (int)mShownModProblems.size());
    return true;
}

// The files the plan adds, takes away or moves
static int countChanges(const ContentAdjust::Plan& plan, const std::vector<std::string>& own)
{
    const std::vector<ContentAdjust::Change> changes = ContentAdjust::changes(plan, own);
    return static_cast<int>(std::count_if(changes.begin(), changes.end(),
        [](const ContentAdjust::Change& change) { return change.kind != ContentAdjust::Change::Kind::Kept; }));
}

void ServerBrowserWindow::fillRequiredMods(bool opening, const std::string& title)
{
    const Networking* networking = Main::get().getNetworking();
    const RequiredModList& mods = networking->getRequiredMods();
    ContentAdjust::Plan plan;
    const bool adjustable = makeAdjustPlan(false, plan);
    std::vector<gui::RequiredModsDialog::Row> rows;
    for (const RequiredModProblem& problem : mShownModProblems)
    {
        gui::RequiredModsDialog::Row row;
        row.problem = adjustable && plan.blocker(problem.file) == nullptr
            ? tr("RequiredModToEnable", { { "file", problem.file } })
            : gui::describeModProblem(problem);
        if (problem.mod < mods.size())
        {
            row.name = mods[problem.mod].name;
            row.version = requiredModVersion(mods[problem.mod]);
            row.link = mods[problem.mod].link;
        }
        rows.push_back(row);
    }
    std::string message = tr("RequiredModsMessage");
    if (adjustable && plan.possible())
        message = tr("AdjustMessage") + "\n"
            + tr("AdjustAutomatic", { { "changes", countChanges(plan, *networking->getConnectContent()) } });
    if (opening)
        mRequiredModsDialog->open(title, message, std::move(rows), nullptr);
    else
        mRequiredModsDialog->updateRows(message, std::move(rows));
    if (adjustable)
        offerAdjust(plan);
}

void ServerBrowserWindow::watchInstalledFiles()
{
    const Networking* networking = Main::get().getNetworking();
    if (networking->getConnectCollections() == nullptr)
        return;
    std::vector<std::string> names;
    for (const auto& file : networking->getDataFilesRefusal().serverFiles)
        names.push_back(file.first);
    for (const RequiredMod& mod : networking->getRequiredMods())
        for (const RequiredModFile& file : mod.files)
            names.push_back(file.name);
    mInstalledFiles.start(*networking->getConnectCollections(), std::move(names));
}

void ServerBrowserWindow::stepInstalledFiles()
{
    if (!mRequiredModsDialog->isOpen() || isPreparing() || !mInstalledFiles.poll())
        return;
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: installed files changed");
    if (mRequiredModsDialog->getDataFileRows().empty())
        fillRequiredMods(false, std::string());
    else
        fillDataFiles(false, std::string());
}

static std::string dataFileState(const DataFileLine& line)
{
    switch (line.state)
    {
        case DataFileLine::State::Loaded:
            return tr("DataFileStateLoaded");
        case DataFileLine::State::Missing:
            return tr("DataFileStateMissing");
        case DataFileLine::State::Different:
            return tr("DataFileStateDifferent");
        case DataFileLine::State::Misplaced:
            return tr("DataFileStateMisplaced", { { "place", static_cast<int>(line.ownPlace) } });
        case DataFileLine::State::Extra:
            return tr("DataFileStateExtra");
    }
    return std::string();
}

static gui::DataFileRow dataFileRow(const DataFileLine& line, const RequiredModList& mods)
{
    gui::DataFileRow row;
    row.place = line.serverPlace;
    row.file = line.file;
    row.state = dataFileState(line);
    row.problem = line.state != DataFileLine::State::Loaded;
    row.tone = row.problem ? gui::RowTone::Problem : gui::RowTone::Plain;
    if (line.mod < mods.size())
    {
        row.mod = mods[line.mod].name;
        row.link = mods[line.mod].link;
    }
    return row;
}

// For a file of the server that is not loaded, or not in its version
static void setInstallAction(gui::DataFileRow& row, const ContentAdjust::Blocker* blocker, bool otherVersionLoaded)
{
    if (blocker == nullptr) // the right version is installed
    {
        row.state = tr("DataFileStateInstalled");
        row.action = tr("DataFileActionTick");
        row.tone = gui::RowTone::Enabled;
    }
    else if (otherVersionLoaded || blocker->kind == ContentAdjust::Blocker::Kind::OtherVersion)
    {
        row.state = tr("DataFileStateDifferent");
        row.action = tr("DataFileActionReplace");
        row.tone = gui::RowTone::Problem;
    }
    else
    {
        row.action = tr("DataFileActionDownload");
        row.tone = gui::RowTone::Download;
    }
}

static void setAdjustAction(gui::DataFileRow& row, const DataFileLine& line, const ContentAdjust::Plan& plan)
{
    switch (line.state)
    {
        case DataFileLine::State::Loaded:
            return;
        case DataFileLine::State::Misplaced:
            row.action = tr("DataFileActionMove");
            row.tone = gui::RowTone::Moved;
            return;
        case DataFileLine::State::Missing:
        case DataFileLine::State::Different:
            setInstallAction(row, plan.blocker(line.file), line.state == DataFileLine::State::Different);
            return;
        case DataFileLine::State::Extra:
            row.action = tr("DataFileActionUntick");
            row.tone = gui::RowTone::Disabled;
            return;
    }
}

static bool needsInstall(const gui::DataFileRow& row)
{
    return row.tone == gui::RowTone::Download || row.tone == gui::RowTone::Problem;
}

// Shows a file of a mod in the row of another one: its state too, when it asks more of the player
static void mergeModRow(gui::DataFileRow& row, const gui::DataFileRow& other)
{
    row.otherFiles.push_back(other.file);
    if (needsInstall(row) || other.tone <= row.tone)
        return;
    row.state = other.state;
    const std::string type = contentFileType(other.file);
    if (type != contentFileType(row.file))
        row.state += " (" + type + ")";
    row.action = other.action;
    row.tone = other.tone;
    row.problem = true;
}

// For each mod, the row of its plugin: of several, the one that asks the most of the player
static std::map<std::size_t, std::size_t> findPluginRows(
    const std::vector<gui::DataFileRow>& rows, const std::vector<DataFileLine>& lines)
{
    std::map<std::size_t, std::size_t> modRows;
    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        if (lines[i].mod == SIZE_MAX || lines[i].serverPlace == 0)
            continue;
        const auto [it, added] = modRows.emplace(lines[i].mod, i);
        if (!added && rows[i].tone > rows[it->second].tone)
            it->second = i;
    }
    return modRows;
}

// A required file out of the load order (Lua mod) joins the row of its mod: its plugin, else its first file.
// "rows" has one row per line
static std::vector<gui::DataFileRow> mergeModRows(
    std::vector<gui::DataFileRow> rows, const std::vector<DataFileLine>& lines)
{
    std::map<std::size_t, std::size_t> modRows = findPluginRows(rows, lines);
    std::vector<bool> merged(rows.size(), false);
    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        if (lines[i].mod == SIZE_MAX || lines[i].serverPlace != 0 || lines[i].state == DataFileLine::State::Extra)
            continue;
        const auto [it, added] = modRows.emplace(lines[i].mod, i);
        merged[i] = !added;
        if (merged[i])
            mergeModRow(rows[it->second], rows[i]);
    }
    std::vector<gui::DataFileRow> result;
    for (std::size_t i = 0; i < rows.size(); ++i)
        if (!merged[i])
            result.push_back(std::move(rows[i]));
    return result;
}

// What the player has to do, when "Adjust" is not offered
static std::string dataFilesMessage(const std::vector<DataFileLine>& lines)
{
    // the launcher does not help with another version of a file
    const bool launcherHelps = std::any_of(lines.begin(), lines.end(),
        [](const DataFileLine& line)
        { return line.state != DataFileLine::State::Loaded && line.state != DataFileLine::State::Different; });
    return tr("DataFilesListMessage") + (launcherHelps ? "\n" + tr("DataFilesHint") : std::string());
}

// What "Adjust" does, or what the player has to install first
static std::string adjustMessage(const std::vector<gui::DataFileRow>& rows, bool possible, int planChanges)
{
    if (possible)
        return tr("AdjustMessage") + "\n" + tr("AdjustAutomatic", { { "changes", planChanges } });
    int changes = 0, downloads = 0, versions = 0;
    for (const gui::DataFileRow& row : rows)
    {
        if (row.tone == gui::RowTone::Download)
            ++downloads;
        else if (row.tone == gui::RowTone::Problem)
            ++versions;
        else if (row.problem)
            ++changes;
    }
    std::string tasks;
    if (downloads > 0)
        tasks = tr("AdjustDownloads", { { "count", downloads } });
    if (versions > 0)
        tasks += (tasks.empty() ? "" : ", ") + tr("AdjustVersions", { { "count", versions } });
    return tr("AdjustMessage") + "\n" + tr("AdjustManual", { { "tasks", tasks } })
        + (versions > 0 ? "\n" + tr("AdjustReplaceHint") : std::string())
        + (changes > 0 ? "\n" + tr("AdjustRest", { { "changes", changes } }) : std::string());
}

bool ServerBrowserWindow::showDataFiles(const std::string& title)
{
    const DataFilesRefusal& refusal = Main::get().getNetworking()->getDataFilesRefusal();
    if (refusal.lines.empty() || refusal.isLanguage())
        return false;
    watchInstalledFiles();
    mConnectDialog->close();
    fillDataFiles(true, title);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: data files shown (%d)", (int)refusal.lines.size());
    return true;
}

void ServerBrowserWindow::fillDataFiles(bool opening, const std::string& title)
{
    const Networking* networking = Main::get().getNetworking();
    const std::vector<DataFileLine>& lines = networking->getDataFilesRefusal().lines;
    ContentAdjust::Plan plan;
    const bool adjustable = makeAdjustPlan(false, plan);
    std::vector<gui::DataFileRow> rows;
    for (const DataFileLine& line : lines)
    {
        gui::DataFileRow row = dataFileRow(line, networking->getRequiredMods());
        if (adjustable)
            setAdjustAction(row, line, plan);
        rows.push_back(std::move(row));
    }
    rows = mergeModRows(std::move(rows), lines);
    const bool toInstall = std::any_of(rows.begin(), rows.end(), needsInstall);
    const std::string message = adjustable && (plan.possible() || toInstall)
        ? adjustMessage(rows, plan.possible(), countChanges(plan, *networking->getConnectContent()))
        : dataFilesMessage(lines);
    if (opening)
    {
        mRequiredModsDialog->setMaxSize(mMainWidget->getSize());
        mRequiredModsDialog->openDataFiles(title, message, std::move(rows), nullptr, "DataFilesColumnState");
    }
    else
        mRequiredModsDialog->updateDataFiles(message, std::move(rows));
    if (adjustable)
        offerAdjust(plan);
    if (adjustable && plan.possible())
        showError(mConnectErrorCode + " : " + tr("AdjustStatus"));
}

bool ServerBrowserWindow::makeAdjustPlan(bool verifyNow, ContentAdjust::Plan& plan) const
{
    const Networking* networking = Main::get().getNetworking();
    if (networking == nullptr || networking->getConnectContent() == nullptr || !mInstalledFiles.started()
        || networking->getJoinedAddress().empty())
        return false;
    plan = ContentAdjust::plan(networking->getDataFilesRefusal().serverFiles, networking->getRequiredMods(),
        *networking->getConnectContent(), mInstalledFiles.checksums(networking->getOwnDataFiles()),
        mInstalledFiles.files(), verifyNow);
    return true;
}

void ServerBrowserWindow::offerAdjust(const ContentAdjust::Plan& plan)
{
    mRequiredModsDialog->setAction(tr("AdjustButton"), plan.possible(), [this]() { startPreparation(); });
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Adjust: offered, %s (%d files to verify)",
        plan.possible() ? "possible" : "a download is needed", (int)plan.toVerify.size());
}

static const RequiredMod* requiredModOf(const RequiredModList& mods, const std::string& fileName)
{
    for (const RequiredMod& mod : mods)
        for (const RequiredModFile& file : mod.files)
            if (Misc::StringUtils::ciEqual(file.name, fileName))
                return &mod;
    return nullptr;
}

static gui::DataFileRow changeRow(const ContentAdjust::Change& change, const RequiredModList& mods)
{
    gui::DataFileRow row;
    row.place = change.place;
    row.file = change.file;
    row.change = change.kind != ContentAdjust::Change::Kind::Kept;
    if (const RequiredMod* mod = requiredModOf(mods, change.file))
    {
        row.mod = mod->name;
        row.link = mod->link;
    }
    switch (change.kind)
    {
        case ContentAdjust::Change::Kind::Kept:
            row.state = tr("AdjustChangeKept");
            break;
        case ContentAdjust::Change::Kind::Moved:
            // in words: the game's fonts have no arrows
            row.state = tr(change.place < change.ownPlace ? "AdjustChangeEarlier" : "AdjustChangeLater",
                { { "place", static_cast<int>(change.ownPlace) } });
            row.tone = gui::RowTone::Moved;
            break;
        case ContentAdjust::Change::Kind::Added:
            row.state = tr("AdjustChangeAdded");
            row.tone = gui::RowTone::Enabled;
            break;
        case ContentAdjust::Change::Kind::Removed:
            row.state = tr("AdjustChangeRemoved");
            row.tone = gui::RowTone::Disabled;
            break;
    }
    return row;
}

void ServerBrowserWindow::startPreparation()
{
    auto plan = std::make_unique<ContentAdjust::Plan>();
    if (!makeAdjustPlan(false, *plan) || !plan->possible())
        return;
    const Networking* networking = Main::get().getNetworking();
    const std::vector<std::string>& own = *networking->getConnectContent();
    std::vector<gui::DataFileRow> rows;
    for (const ContentAdjust::Change& change : ContentAdjust::changes(*plan, own))
        rows.push_back(changeRow(change, networking->getRequiredMods()));
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Adjust: preparing %d rows, %d files to verify", (int)rows.size(),
        (int)plan->toVerify.size());
    mAdjustAddr = networking->getJoinedAddress();
    mAdjustChanges = countChanges(*plan, own);
    mAdjustPlan = std::move(plan);
    mAdjustReported = false;
    const std::string server = serverNameOf(mAdjustAddr);
    mRequiredModsDialog->setMaxSize(mMainWidget->getSize());
    mRequiredModsDialog->openDataFiles(tr("AdjustTitle", { { "server", server.empty() ? mAdjustAddr : server } }),
        std::string(), std::move(rows), [this]() { mAdjustPlan.reset(); }, "DataFilesColumnChange");
    mRequiredModsDialog->setCloseCaption(tr("Cancel"));
    mRequiredModsDialog->setAction(tr("AdjustRestart"), false, [this]() { restartAdjusted(); });
    updatePreparation();
}

void ServerBrowserWindow::stepPreparation()
{
    if (mAdjustPlan == nullptr || !mAdjustPlan->verifying() || !mRequiredModsDialog->isOpen())
        return;
    const Networking* networking = Main::get().getNetworking();
    if (networking == nullptr)
        return;
    ContentAdjust::verifyNext(*mAdjustPlan, networking->getRequiredMods(), mInstalledFiles.files());
    updatePreparation();
}

static std::string preparationMessage(const ContentAdjust::Plan& plan)
{
    if (plan.verifying())
        return tr("AdjustVerifying",
                   { { "done", static_cast<int>(plan.verified) },
                       { "count", static_cast<int>(plan.toVerify.size()) } })
            + "\n" + plan.toVerify[plan.verified].first;
    if (plan.possible())
        return tr("AdjustReady", { { "count", static_cast<int>(plan.content.size()) } });
    std::string message = tr("AdjustBlocked");
    for (const ContentAdjust::Blocker& blocker : plan.blockers)
        message += "\n" + blocker.file;
    return message;
}

void ServerBrowserWindow::updatePreparation()
{
    const ContentAdjust::Plan& plan = *mAdjustPlan;
    mRequiredModsDialog->setMessage(preparationMessage(plan));
    mRequiredModsDialog->setActionEnabled(!plan.verifying() && plan.possible());
    if (plan.verifying() || mAdjustReported)
        return;
    mAdjustReported = true;
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Adjust: %s, %d files verified", plan.possible() ? "ready" : "blocked",
        (int)plan.toVerify.size());
}

static std::string joinNames(const std::vector<std::string>& names)
{
    std::string text;
    for (const std::string& name : names)
        text += (text.empty() ? "" : ", ") + name;
    return text;
}

bool ServerBrowserWindow::relaunchAdjusted(const ContentAdjust::Plan& plan, const std::string& addr, int changes)
{
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Adjust: restarting with %d content files: %s", (int)plan.content.size(),
        joinNames(plan.content).c_str());
    const LocalSystem* system = Main::get().getLocalSystem();
    ContentAdjust::SignIn signIn;
    if (system->serverPassword != TES3MP_DEFAULT_PASSW)
        signIn.serverPassword = system->serverPassword;
    signIn.serverPasswordTyped = ServerPasswords::isPending(addr);
    signIn.keepServerPassword = ServerPasswords::isPending(addr, true);
    signIn.character = system->playerName;
    signIn.newCharacter = system->connectIntent == BaseSystem::IntentCreate;
    if (CharacterRegistry::isPendingKept(addr))
        signIn.passwordHash = system->getPasswordHash();
    const std::string server = serverNameOf(addr);
    if (!ContentAdjust::relaunch(plan.content, addr, signIn, server.empty() ? addr : server, changes))
        return false;
    MWBase::Environment::get().getStateManager()->requestQuit();
    return true;
}

void ServerBrowserWindow::restartAdjusted()
{
    if (mAdjustPlan == nullptr || mAdjustPlan->verifying() || !mAdjustPlan->possible())
        return;
    if (!relaunchAdjusted(*mAdjustPlan, mAdjustAddr, mAdjustChanges))
        mRequiredModsDialog->setMessage(tr("AdjustFailed"));
}

std::string ServerBrowserWindow::adjustAndConnect()
{
    ContentAdjust::Plan plan;
    if (!makeAdjustPlan(true, plan))
        return "no join to adjust";
    if (!plan.possible())
    {
        std::string text = "impossible:";
        for (const ContentAdjust::Blocker& blocker : plan.blockers)
            text += " " + blocker.file
                + (blocker.kind == ContentAdjust::Blocker::Kind::NotInstalled ? " not installed" : " other version")
                + " link=" + (blocker.link.empty() ? "-" : blocker.link) + ";";
        return text;
    }
    if (!relaunchAdjusted(plan, Main::get().getNetworking()->getJoinedAddress(), 0))
        return "not started again";
    return "started again with " + joinNames(plan.content);
}

void ServerBrowserWindow::askModCount(const std::string& addr)
{
    if (mModCountsAsked.count(addr) || mModQueries.count(addr))
        return;
    const std::size_t colon = addr.rfind(':');
    const int port = colon == std::string::npos ? 0 : std::atoi(addr.c_str() + colon + 1);
    if (colon == std::string::npos || port <= 0 || port > 65535)
        return;
    // the thread owns a share of the state, never the window
    std::shared_ptr<ServerDetailsQuery> query = std::make_shared<ServerDetailsQuery>();
    mModQueries[addr] = query;
    mModCountsAsked.insert(addr);
    const std::string host = addr.substr(0, colon);
    BackgroundTasks::run([query, host, port]() {
        ServerDetails details;
        const bool answered = MasterQuery::queryDetails(host, static_cast<unsigned short>(port), details);
        {
            std::lock_guard<std::mutex> lock(query->mutex);
            query->details = std::move(details);
        }
        query->answered = answered;
        query->done = true;
    });
}

void ServerBrowserWindow::pollModQueries()
{
    bool changed = false;
    for (auto it = mModQueries.begin(); it != mModQueries.end();)
    {
        if (!it->second->done)
        {
            ++it;
            continue;
        }
        int count = -1;
        if (it->second->answered)
        {
            std::lock_guard<std::mutex> lock(it->second->mutex);
            const ServerDetails& details = it->second->details;
            count = static_cast<int>(details.mods.size());
            mLanguages[it->first] = gui::sortServerRules(details.rules).language;
        }
        mModCounts[it->first] = count;
        LOG_MESSAGE_SIMPLE(ClientExtension::traceLevel(), "Server browser: %s required mods: %d", it->first.c_str(), count);
        changed = changed || it->first == mSelectedAddr;
        it = mModQueries.erase(it);
    }
    if (changed)
        updateDetails();
}

std::string ServerBrowserWindow::moddedCaption(const std::string& addr) const
{
    const auto found = mModCounts.find(addr);
    if (found == mModCounts.end())
        return mModQueries.count(addr) ? "..." : tr("Unknown");
    return found->second < 0 ? tr("Unknown") : gui::moddedText(static_cast<std::size_t>(found->second));
}

bool ServerBrowserWindow::needsPassword(const std::string& addr) const
{
    // tested in Direct connect: the latest answer of this server
    if (mTab == Tab::Direct && mTestState == TestState::Answered && mTestAddr == addr && !mTestEntry.version.empty())
        return mTestEntry.queryData.GetPassword();
    for (const ServerEntry& sd : mServers)
        if (sd.addr == addr && !sd.version.empty())
            return sd.queryData.GetPassword();
    return sPasswordRefused.count(addr) != 0; // not listed (direct connect, list refilling): known from a refusal
}

// as TES3MP 0.8.1, a server with a lock asks its password before the connection (masked, OK / Cancel)
void ServerBrowserWindow::askPassword(const std::string& addr, const std::string& account, bool remember)
{
    std::string name;
    for (const ServerEntry& sd : mServers)
        if (sd.addr == addr && !sd.version.empty())
            name = sd.queryData.GetName();
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: password asked for %s", addr.c_str());
    gui::PromptDialog::Options options;
    options.title = tr("PasswordNeededTitle");
    options.message = (name.empty() ? std::string() : name + "\n") + tr("PasswordNeededMessage"); // no address: sensitive
    options.input = true;
    options.masked = true;
    if (ServerPasswords::canKeep())
    {
        options.check = tr("PasswordRemember");
        options.checkTip = tr("CharacterRememberTip");
        options.checked = remember || ServerPasswords::isPending(addr, true); // asked again after a failed join
    }
    options.cancel = true;
    mConnectErrorCode.clear();
    mConnectDialog->open(options,
        [this, addr, account](const std::string& password)
        {
            sRememberPasswordAddr = mConnectDialog->getChecked() ? addr : std::string();
            if (account.empty())
                connectWith(addr, password);
            else
                playCharacter(addr, account, password);
        },
        [addr]() { LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: password cancelled for %s", addr.c_str()); });
}

// one line of the card, cut with "..." and whole in its tool tip when longer than the card
static void setCardLine(MyGUI::TextBox* box, const std::string& text)
{
    const bool cut = setFittedCaption(box, text, box->getWidth());
    setTextToolTip(box, cut ? text : std::string());
    box->setNeedMouseFocus(cut);
}

// the status keeps one line, cut with "..." (whole in its tool tip); errors in full in the window
void ServerBrowserWindow::setStatus(const std::string& text)
{
    mStatusText = text;
    setCardLine(mStatusLabel, text);
}

void ServerBrowserWindow::updateStatus()
{
    // the empty list text follows the list even while an error is shown in the status line
    const std::string empty = emptyText();
    mEmptyLabel->setCaption(empty);
    mEmptyLabel->setVisible(!empty.empty());
    if (!mError.empty())
    {
        mStatusLabel->setTextColour(COLOUR_INCOMPATIBLE);
        setStatus(mError);
        return;
    }
    mStatusLabel->setTextColour(fontColour("normal"));
    if (mTab == Tab::Direct)
        setStatus(tr("BrowserStatusDirect"));
    else if (mQueryRunning) // the wait is shown, a dot more every 0.4 s
        setStatus(tr("BrowserRefreshing") + std::string(mRefreshDots, '.'));
    else if (mTab == Tab::Internet && isRefreshFailed()) // until the next refresh that succeeds
    {
        mStatusLabel->setTextColour(COLOUR_INCOMPATIBLE);
        setStatus(tr("BrowserStatusRefreshFailed")
            + (mUpdatedAt.empty() ? std::string() : tr("BrowserStatusListOf", { { "time", mUpdatedAt } })));
    }
    else
    {
        size_t total = 0;
        for (const ServerEntry& sd : mServers)
            if (mTab == Tab::Internet || sd.favorite)
                ++total;
        const size_t shown = mListed.size();
        std::string status = tr("BrowserStatusShown", { { "count", static_cast<int>(shown) } });
        if (shown < total)
            status += tr("BrowserStatusIncompatibleHidden", { { "count", static_cast<int>(total - shown) } });
        if (mTab == Tab::Favorites && total == 0)
            status = tr("BrowserStatusNoFavourite");
        else if (mTab == Tab::Internet && mServers.empty())
            status = tr("BrowserStatusNoServer");
        if (mTab == Tab::Internet && !mMasterConfigured)
            status += tr("BrowserStatusNoMaster");
        status += ".";
        if (!mUpdatedAt.empty())
            status += tr("BrowserStatusUpdatedAt", { { "time", mUpdatedAt } });
        setStatus(status);
    }
}

// why the list is empty, over the list
std::string ServerBrowserWindow::emptyText() const
{
    if (mTab == Tab::Direct || mQueryRunning || !mListed.empty())
        return "";
    size_t total = 0;
    for (const ServerEntry& sd : mServers)
        if (mTab == Tab::Internet || sd.favorite)
            ++total;
    if (mTab == Tab::Favorites && total == 0)
        return tr("BrowserEmptyNoFavourite");
    if (total == 0 && !mMasterConfigured)
        return tr("BrowserEmptyNoMaster");
    if (total == 0 && !mMasterAnswered)
        return tr("BrowserEmptyMasterSilent");
    if (total == 0)
        return tr("BrowserEmptyNoServer");
    return tr("BrowserEmptyAllIncompatible", { { "count", static_cast<int>(total) } });
}

void ServerBrowserWindow::updateRefreshing(float dt)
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

void ServerBrowserWindow::fitToScreen()
{
    // the layout is drawn at its full size; its widgets follow a smaller window by their alignments
    static const MyGUI::IntSize FULL_SIZE(1097, 682); // MW_Window, title bar
    const MyGUI::IntSize view = mTestView.width > 0 ? mTestView : mViewSize;
    mMainWidget->setSize(std::min(FULL_SIZE.width, view.width - 16), std::min(FULL_SIZE.height, view.height - 16));
    center();
}

void ServerBrowserWindow::fitToTestView(const MyGUI::IntSize& view)
{
    mTestView = view;
    fitToScreen();
    placeCardButtons(); // Join moved with the card
    updateStatus(); // cut again at the new width
}

void ServerBrowserWindow::refresh()
{
    // a refusal or a disconnection reason stays shown until the player acts
    const std::string lastErr = Main::get().getNetworking()->getLastError();
    if (!lastErr.empty())
    {
        Main::get().getNetworking()->setLastError("");
        reportError(lastErr);
    }
    if (mQueryRunning)
    {
        mRefreshPending = true; // a favourite added during a query is listed by the next one
        return;
    }
    startQuery(); // the list stays shown and usable until the new one replaces it
    mRefreshAnim = 0.f;
    mRefreshDots = 1;
    updateRefreshing(0.f);
    updateStatus();
}
void ServerBrowserWindow::startQuery()
{
    mQueryRunning = true;
    updateStatus(); // wait shown, empty list text hidden at once

    const std::vector<std::string> favorites = mFavorites;
    // Master server of the settings; none set: no query, only the servers of this computer and the favourites
    const std::string masterAddress = ClientSettings::masterAddress();
    const unsigned short masterPort = ClientSettings::masterPort();
    // the servers this master server gave last, listed again when it does not answer
    const std::string master = masterAddress + ":" + std::to_string(masterPort);
    std::vector<ServerEntry> previous;
    if (master == mListMaster)
        std::copy_if(mServers.begin(), mServers.end(), std::back_inserter(previous),
            [](const ServerEntry& entry) { return entry.fromMaster; });
    mListMaster = master;
    mMasterConfigured = !masterAddress.empty();
    if (mMasterConfigured)
        LOG_MESSAGE_SIMPLE(ClientExtension::traceLevel(), "Server browser: querying master server %s:%u",
            masterAddress.c_str(), static_cast<unsigned>(masterPort));
    else
        LOG_MESSAGE_SIMPLE(ClientExtension::traceLevel(), "Server browser: no master server set, no master query");
    // servers of this computer (ports 25565 to 25569), listed when they answer with one of our versions; favourites,
    // always listed. Each with the name it has until it gives its own
    std::vector<std::pair<std::string, std::string>> extraServers;
    const auto addExtra = [&](const std::string& addr) {
        extraServers.emplace_back(addr, tr("BrowserLocalServerName", { { "port", addr.substr(addr.rfind(':') + 1) } }));
    };
    for (unsigned short port = 25565; port < 25570; ++port)
        addExtra("127.0.0.1:" + std::to_string(port));
    for (const std::string& addr : favorites)
        if (std::none_of(extraServers.begin(), extraServers.end(), [&](const auto& extra) { return extra.first == addr; }))
            addExtra(addr);

    // the query owns a share of its result, never the browser, which may be destroyed before it ends
    std::shared_ptr<ListQuery> query = std::make_shared<ListQuery>();
    mQuery = query;
    BackgroundTasks::run([query, favorites, masterAddress, masterPort, extraServers, previous = std::move(previous)]() mutable
    {
        decltype(MasterQuery().query()) result;
        bool masterAnswered = true;
        if (!masterAddress.empty())
        {
            MasterQuery mq;
            mq.setServer(masterAddress, masterPort);
            result = mq.query();
            masterAnswered = mq.answered();
        }

        // Build entries first (without ping)
        std::vector<ServerEntry> tmp;
        std::vector<std::pair<std::string, unsigned short>> pingTargets;
        for (auto& kv : result)
        {
            ServerEntry entry;
            entry.addrRak   = kv.first;
            entry.queryData = kv.second;
            std::string host = kv.first.ToString(false);
            unsigned short port = kv.first.GetPort();
            entry.addr = host + ":" + std::to_string(port);
            entry.ping = -1;
            entry.version = kv.second.GetVersion();
            entry.fromMaster = true;
            pingTargets.push_back({host, port});
            tmp.push_back(std::move(entry));
        }

        if (!masterAnswered)
            for (ServerEntry& entry : previous)
            {
                std::string host;
                unsigned short port;
                if (splitAddress(entry.addr, host, port))
                    pingTargets.push_back({ host, port });
                entry.ping = -1;
                tmp.push_back(std::move(entry));
            }

        for (const auto& extra : extraServers)
        {
            const std::string& addr = extra.first;
            std::string host;
            unsigned short port;
            if (!splitAddress(addr, host, port))
                continue;
            if (std::none_of(tmp.begin(), tmp.end(), [&](const ServerEntry& e) { return e.addr == addr; }))
                pingTargets.push_back({ host, port });
        }

        // Ping all servers in parallel (single 2s wait for all)
        std::map<std::string, std::string> answers;
        std::map<std::string, uint64_t> identities;
        auto pings = MasterQuery::pingServers(pingTargets, &answers, &identities);

        // a server of this computer also announced to the master server: once in the list, by its local address, unless
        // the other is a favourite. Many routers do not let its public address be reached from here: silent, it is
        // known by its port and its name
        std::set<uint64_t> localServers;
        std::set<std::pair<unsigned short, std::string>> localNames;
        for (const auto& [addr, answerText] : answers)
        {
            std::string host;
            unsigned short port;
            PingAnswer answer;
            if (!splitAddress(addr, host, port) || host != "127.0.0.1")
                continue;
            localServers.insert(identities[addr]);
            if (parsePingAnswer(answerText, answer) && !answer.name.empty())
                localNames.emplace(port, answer.name);
        }
        std::erase_if(tmp, [&](const ServerEntry& entry) {
            std::string host;
            unsigned short port;
            if (!splitAddress(entry.addr, host, port) || host == "127.0.0.1"
                || std::find(favorites.begin(), favorites.end(), entry.addr) != favorites.end())
                return false;
            const auto identity = identities.find(entry.addr);
            return identity != identities.end() ? localServers.count(identity->second) != 0
                                                : localNames.count({ port, entry.queryData.GetName() }) != 0;
        });

        for (const auto& extra : extraServers)
        {
            const std::string& addr = extra.first;
            if (std::any_of(tmp.begin(), tmp.end(), [&](const ServerEntry& e) { return e.addr == addr; }))
                continue;
            const bool favorite = std::find(favorites.begin(), favorites.end(), addr) != favorites.end();
            const bool answered = answers.count(addr) != 0;
            if (!answered && !favorite)
                continue;
            ServerEntry entry;
            entry.addr = addr;
            entry.addrRak.FromString(addr.c_str(), ':');
            entry.queryData.SetName(answered ? extra.second.c_str() : addr.c_str());
            entry.offline = !answered;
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

            // version and protocol from the ping answer of our servers, else the version announced to the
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
                if (answer.players >= 0)
                    entry.queryData.SetPlayers(answer.players);
                entry.description = answer.description;
            }
            // else the description relayed by the master server (rule "description", whatever its case)
            if (entry.description.empty())
                entry.description = gui::ruleDescription(entry.queryData).substr(0, 400);
            entry.compatible = !entry.version.empty() && entry.version == own.version
                && (entry.protocol < 0 || entry.protocol == static_cast<int>(own.protocol));
        }

        {
            std::lock_guard<std::mutex> lock(query->mutex);
            query->servers = std::move(tmp);
            query->masterAnswered = masterAnswered;
        }
        query->done = true;
    });
}


bool ServerBrowserWindow::isFavorite(const std::string& addr) const
{
    return std::find(mFavorites.begin(), mFavorites.end(), addr) != mFavorites.end();
}

const ServerEntry* ServerBrowserWindow::selectedEntry() const
{
    if (mSelectedAddr.empty())
        return nullptr;
    for (size_t index : mListed)
        if (mServers[index].addr == mSelectedAddr)
            return &mServers[index];
    return nullptr;
}

std::string ServerBrowserWindow::compatibilityText(const ServerEntry& sd) const
{
    if (sd.offline)
        return tr("BrowserCompatOffline");
    if (sd.version.empty())
        return tr("BrowserCompatUnknown");
    if (sd.compatible)
        return tr("BrowserCompatYes");
    const VersionCheck::Info own = VersionCheck::own();
    if (sd.version == own.version)
        return tr("BrowserCompatProtocol", { { "protocol", std::to_string(sd.protocol) }, { "own", std::to_string(own.protocol) } });
    return tr("BrowserCompatVersion", { { "version", own.version } }); // short, one line of the card
}

void ServerBrowserWindow::populateList(bool keepScroll)
{
    // a silent server is only listed as a favourite
    std::erase_if(mServers, [this](const ServerEntry& sd) { return sd.offline && !isFavorite(sd.addr); });

    // Compatibility against the version of the client now (the test bench may change it between two lists)
    const VersionCheck::Info own = VersionCheck::own();
    for (ServerEntry& sd : mServers)
    {
        sd.compatible = !sd.version.empty() && sd.version == own.version
            && (sd.protocol < 0 || sd.protocol == static_cast<int>(own.protocol));
        sd.favorite = isFavorite(sd.addr);
    }

    // Sort: favourites first, then most players; equal players sorted by ping asc; unqueried (-1) go last
    // (sort by column)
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
    // rows of the list widget, in the default order; the list sorts them by the chosen column,
    // ties in the default order, unknown values (no answer) last (icons and tool tips in the cells)
    mListed.clear();
    std::vector<Tes3mpRowList::Row> rows;
    for (size_t i : order)
    {
        if (mTab == Tab::Direct)
            break;
        const ServerEntry& sd = mServers[i];
        if (mTab == Tab::Favorites && !sd.favorite)
            continue;
        // incompatible servers hidden unless asked; a favourite without answer stays (version unknown)
        if (!sd.compatible && !mShowIncompatible && !sd.version.empty())
            continue;

        std::string name = sd.queryData.GetName();
        if (name.empty())
            name = tr("BrowserUnnamed");
        Tes3mpRowList::Row row;
        row.key = sd.addr;
        row.dimmed = !sd.compatible && !sd.version.empty();
        row.cells.resize(COLUMNS.size());
        // icons and tool tips (favourite, password, incompatible version, ping in three states), full in red
        if (sd.favorite)
        {
            row.cells[COL_FAVORITE].icon = ICON_FAVORITE;
            row.cells[COL_FAVORITE].toolTip = tr("BrowserInFavourites");
        }
        row.cells[COL_NAME].text = name;
        row.cells[COL_NAME].toolTip = sd.description;
        if (!sd.version.empty() && sd.queryData.GetPassword())
        {
            row.cells[COL_PASSWORD].icon = ICON_PASSWORD;
            row.cells[COL_PASSWORD].toolTip = tr("BrowserPasswordTip");
        }
        row.cells[COL_VERSION].text = shownVersion(sd);
        row.cells[COL_VERSION].unknown = sd.version.empty();
        // compatibility in colour, on the version cell
        row.cells[COL_VERSION].colour = sd.version.empty() ? COLOUR_UNKNOWN : (sd.compatible ? COLOUR_COMPATIBLE : COLOUR_INCOMPATIBLE);
        row.cells[COL_VERSION].toolTip = compatibilityText(sd);
        if (!sd.version.empty() && !sd.compatible)
            row.cells[COL_VERSION].icon = ICON_WARNING;
        row.cells[COL_PLAYERS].text = std::to_string(sd.queryData.GetPlayers()) + "/" + std::to_string(sd.queryData.GetMaxPlayers());
        row.cells[COL_PLAYERS].sortNumber = sd.queryData.GetPlayers();
        if (isFull(sd))
        {
            row.cells[COL_PLAYERS].colour = COLOUR_INCOMPATIBLE;
            row.cells[COL_PLAYERS].toolTip = tr("BrowserFullTip");
        }
        row.cells[COL_PING] = pingCell(sd.ping, sd.offline);
        row.cells[COL_MODE].text = sd.queryData.GetGameMode();
        rows.push_back(std::move(row));
        mListed.push_back(i);
    }
    mServerList->setRows(std::move(rows));

    updateSelection(keepScroll);
}

void ServerBrowserWindow::updateSelection(bool keepScroll)
{
    mServerList->setSelectedKey(mSelectedAddr, !keepScroll);
    updateDetails();
    updateStatus();
}

void ServerBrowserWindow::updateDetails()
{
    const ServerEntry* sd = selectedEntry();
    if (sd == nullptr)
    {
        setCardLine(mCardName, tr("BrowserNoServerSelected"));
        for (MyGUI::TextBox* box : { mCardAddress, mCardVersion, mCardCompat, mCardPlayers, mCardPing, mCardMode, mCardPassword, mCardModded, mCardLanguage })
            box->setCaption("");
        mCardDescription->setOnlyText("");
        mButtonJoin->setEnabled(false);
        mFavoriteCaptionRemove = false;
        mButtonFavorite->setEnabled(false);
        mButtonDetails->setEnabled(false);
        mCardLinks->setLinks({});
        updateCardCharacters("");
        placeCardButtons();
        return;
    }

    setCardLine(mCardName, sd->queryData.GetName());
    setCardLine(mCardAddress, sd->addr + (isLocalAddress(sd->addr) ? tr("ThisComputer") : ""));
    std::string version = sd->version.empty() ? tr("Unknown") : sd->version;
    if (sd->protocol >= 0)
        version += tr("VersionProtocol", { { "protocol", std::to_string(sd->protocol) } });
    setCardLine(mCardVersion, version);
    setCardLine(mCardCompat, compatibilityText(*sd));
    mCardCompat->setTextColour(sd->version.empty() ? COLOUR_UNKNOWN : (sd->compatible ? COLOUR_COMPATIBLE : COLOUR_INCOMPATIBLE));
    mCardPlayers->setCaption(std::to_string(sd->queryData.GetPlayers()) + " / " + std::to_string(sd->queryData.GetMaxPlayers())
        + (isFull(*sd) ? tr("FullSuffix") : ""));
    mCardPlayers->setTextColour(isFull(*sd) ? COLOUR_INCOMPATIBLE : mCardPlayersColour);
    // description given by the server, as text (no MyGUI colour tags)
    mCardDescription->setOnlyText(sd->description);
    mCardPing->setCaption(sd->ping >= 0 ? std::to_string(sd->ping) + " ms" : (sd->offline ? tr("Offline") : "---"));
    setCardLine(mCardMode, sd->queryData.GetGameMode());
    mCardPassword->setCaption(sd->version.empty() ? tr("Unknown") : (sd->queryData.GetPassword() ? tr("Yes") : tr("No")));
    // our servers (they answered the ping with their protocol) give their required mods with their details
    if (sd->protocol >= 0)
        askModCount(sd->addr);
    // a TES3MP 0.8.1 server: its content files, given by the master server
    if (sd->protocol < 0 && !sd->queryData.plugins.empty())
        mCardModded->setCaption(gui::moddedText(sd->queryData.plugins.size()));
    else
        mCardModded->setCaption(moddedCaption(sd->addr));
    // the language of its Morrowind, told by our servers with their details
    const auto language = mLanguages.find(sd->addr);
    setCardLine(mCardLanguage, language == mLanguages.end() && mModQueries.count(sd->addr) ? std::string("...")
            : gui::languageText(language == mLanguages.end() ? std::string() : language->second));
    mCardLinks->setLinks(gui::sortServerRules(gui::masterRules(sd->queryData)).links);

    mButtonJoin->setEnabled(true);
    mFavoriteCaptionRemove = sd->favorite;
    mButtonFavorite->setEnabled(true);
    mButtonDetails->setEnabled(true);
    updateCardCharacters(sd->addr);
    placeCardButtons();
}

void ServerBrowserWindow::updateCardCharacters(const std::string& addr)
{
    // the player's characters on this server, newest first: three names, then how many more; Join lists them all
    mCardAccounts.clear();
    if (!addr.empty())
        for (const KnownCharacter& known : CharacterRegistry::list())
            if (known.isOn(addr) && !known.account.empty())
                mCardAccounts.push_back(known.account);
    std::string names;
    for (size_t i = 0; i < mCardAccounts.size() && i < 3; ++i)
        names += (i ? ", " : "") + mCardAccounts[i];
    if (mCardAccounts.size() > 3)
        names += tr("BrowserCardMore", { { "count", std::to_string(mCardAccounts.size() - 3) } });
    const bool known = !mCardAccounts.empty();
    mCardCharacters->setCaption(known ? MyGUI::TextIterator::toTagsString(tr("BrowserCardCharacters", { { "names", names } })) : "");
    mCardCharacters->setVisible(known);
}

MyGUI::IntPoint ServerBrowserWindow::filterCheckPoint(bool onBox) const
{
    const MyGUI::IntCoord coord = mFilterCheck->getAbsoluteCoord();
    return MyGUI::IntPoint(coord.left + (onBox ? 8 : 60), coord.top + coord.height / 2);
}

void ServerBrowserWindow::placeCardButtons()
{
    // Join keeps the right edge (layout), Details goes beside it: both act on the server. The favourite button keeps
    // the left edge; its long caption gives way to a short one when it would reach Details (narrow screen, large font)
    // all three resting on the card's bottom margin, as the window's own buttons
    const int bottom = mCard->getHeight() - WINDOW_PADDING;
    alignButtonsRight(mCard->getWidth() - WINDOW_PADDING, bottom, { mButtonJoin, mButtonDetails });
    mButtonFavorite->setCaption(mFavoriteCaptionRemove ? tr("BrowserRemoveFromFavourites") : tr("AddToFavourites"));
    if (mButtonFavorite->getRight() + WIDGET_SPACING > mButtonDetails->getLeft())
        mButtonFavorite->setCaption(mFavoriteCaptionRemove ? tr("BrowserUnfavouriteShort") : tr("BrowserFavouriteShort"));
    alignButtonsLeft(WINDOW_PADDING, bottom, { mButtonFavorite });

    // the names under the server's lines; on a card too short for them (small screen), in Join's tool tip instead
    setTextToolTip(mButtonJoin, std::string());
    int top = mCardLanguage->getBottom() + WIDGET_SPACING;
    if (!mCardAccounts.empty())
    {
        mCardCharacters->setCoord(WINDOW_PADDING, top, mCard->getWidth() - 2 * WINDOW_PADDING, mCardCharacters->getHeight());
        const bool fits = mCardCharacters->getBottom() + WIDGET_SPACING <= mButtonJoin->getTop();
        mCardCharacters->setVisible(fits);
        if (!fits)
            setTextToolTip(mButtonJoin, MyGUI::TextIterator::getOnlyText(mCardCharacters->getCaption()).asUTF8());
        else
            top = mCardCharacters->getBottom() + WIDGET_SPACING;
    }
    // the server's links under them, the rows that do not fit above the buttons left out
    mCardLinks->place(WINDOW_PADDING, top, mCard->getWidth() - 2 * WINDOW_PADDING, mButtonJoin->getTop() - WIDGET_SPACING);
}

bool ServerBrowserWindow::clickCardLink(size_t index)
{
    return mCardLinks->click(index);
}

void ServerBrowserWindow::addTestServer(const ServerEntry& entry)
{
    mServers.erase(std::remove_if(mServers.begin(), mServers.end(), [&](const ServerEntry& e) { return e.addr == entry.addr; }),
        mServers.end());
    mServers.push_back(entry);
    mServers.back().fromMaster = true;
    // as the query does with the master server's answer
    if (mServers.back().description.empty())
        mServers.back().description = gui::ruleDescription(entry.queryData).substr(0, 400);
    populateList();
}

std::string ServerBrowserWindow::describeCardButtons() const
{
    // left-right of each button of the card, and the pairs drawn over one another
    const MyGUI::Widget* buttons[] = { mButtonFavorite, mButtonDetails, mButtonJoin, mCardCharacters };
    const size_t count = sizeof(buttons) / sizeof(buttons[0]);
    int overlap = 0;
    for (size_t i = 0; i < count; ++i)
        for (size_t j = i + 1; j < count; ++j)
            if (buttons[i]->getVisible() && buttons[j]->getVisible() && buttons[i]->getLeft() < buttons[j]->getRight() && buttons[j]->getLeft() < buttons[i]->getRight()
                && buttons[i]->getTop() < buttons[j]->getBottom() && buttons[j]->getTop() < buttons[i]->getBottom())
                ++overlap;
    std::ostringstream out;
    out << "cardbuttons=fav:" << mButtonFavorite->getLeft() << "-" << mButtonFavorite->getRight() << ",details:"
        << mButtonDetails->getLeft() << "-" << mButtonDetails->getRight() << ",join:" << mButtonJoin->getLeft() << "-"
        << mButtonJoin->getRight() << ",card:" << mCard->getWidth() << " cardoverlap=" << overlap << " favcaption=\""
        << mButtonFavorite->getCaption().asUTF8() << "\"";
    // the characters line: names, inside the card, under the server's lines and above the buttons
    out << " chars=" << mCardAccounts.size() << " joinshown=" << (mButtonJoin->getVisible() ? 1 : 0);
    if (!mCardAccounts.empty())
        out << " cardchars=\"" << mCardCharacters->getCaption().asUTF8() << "\" cardcharsshown="
            << (mCardCharacters->getVisible() ? 1 : 0) << " cardcharsclear="
            << (!mCardCharacters->getVisible() || (mCardCharacters->getTop() >= mCardLanguage->getBottom()
                   && mCardCharacters->getBottom() <= mButtonJoin->getTop()) ? 1 : 0)
            << " cardcharsat=" << mCardCharacters->getTop() << "-" << mCardCharacters->getBottom() << ",join:"
            << mButtonJoin->getTop();
    // the server's links: inside the card, above the buttons
    out << " cardlinks=" << mCardLinks->describe() << " cardlinksclear="
        << (mCardLinks->bottom() + WIDGET_SPACING <= mButtonJoin->getTop() ? 1 : 0);
    if (mLinkDialog->isOpen())
        out << " cardlinkquestion=\"" << oneLine(mLinkDialog->getOptions().message) << "\"";
    return out.str();
}

void ServerBrowserWindow::onDetailsClicked(MyGUI::Widget* /*sender*/)
{
    clickDetails();
}

bool ServerBrowserWindow::clickDetails()
{
    const ServerEntry* sd = selectedEntry();
    if (sd == nullptr)
        return false;
    // what the list knows at once (the master server gives the players and rules of TES3MP 0.8.1 servers)
    ServerDetails known;
    known.name = sd->queryData.GetName();
    known.description = sd->description;
    known.version = sd->version;
    known.protocol = sd->protocol;
    known.gameMode = sd->queryData.GetGameMode();
    known.maxPlayers = sd->queryData.GetMaxPlayers();
    known.passworded = sd->queryData.GetPassword() != 0;
    known.players = sd->queryData.players;
    // the description and the links leave the rules in the window
    known.rules = gui::masterRules(sd->queryData);
    // a TES3MP 0.8.1 server does not give its required mods: its content files, their versions taken from the rules
    if (sd->protocol < 0)
        known.mods = gui::contentFileMods(sd->queryData.plugins, known.rules);
    LOG_MESSAGE_SIMPLE(ClientExtension::traceLevel(), "Server browser: details of %s", sd->addr.c_str());
    // our servers (they answered the ping with their protocol) are asked for their details
    mDetailsWindow->open(sd->addr, known, sd->queryData.GetPlayers(), sd->protocol >= 0);
    return true;
}

void ServerBrowserWindow::onTabChanged(MyGUI::TabControl* /*sender*/, size_t index)
{
    selectTab(static_cast<Tab>(std::min<size_t>(index, 2)));
}

void ServerBrowserWindow::selectTab(Tab tab)
{
    mTab = tab;
    if (mTabs->getIndexSelected() != static_cast<size_t>(tab))
        mTabs->setIndexSelected(static_cast<size_t>(tab));
    const bool direct = tab == Tab::Direct;
    mListPanel->setVisible(!direct);
    mCard->setVisible(!direct);
    mDirectPanel->setVisible(direct);
    mFilterCheck->setVisible(!direct); // a filter of the server lists, none in Direct connect
    populateList();
    // hidden (being built), it would be saved as the focus to give back to the menu under the browser
    if (isVisible())
        MyGUI::InputManager::getInstance().setKeyFocusWidget(direct ? static_cast<MyGUI::Widget*>(mEditHost) : mServerList);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: tab %s", tabName(tab));
}

bool ServerBrowserWindow::selectServer(const std::string& addr)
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

void ServerBrowserWindow::onSelectionChanged(Tes3mpRowList* /*sender*/, const std::string& addr)
{
    mSelectedAddr = addr;
    updateDetails();
    updateStatus();
}

void ServerBrowserWindow::onRowActivated(Tes3mpRowList* /*sender*/, const std::string& addr)
{
    if (selectServer(addr))
        onJoinClicked(nullptr);
}

void ServerBrowserWindow::onUnhandledKey(Tes3mpRowList* /*sender*/, MyGUI::KeyCode key)
{
    if (key == MyGUI::KeyCode::F5)
        onRefreshClicked(nullptr);
}

bool ServerBrowserWindow::pressKey(const std::string& key)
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

bool ServerBrowserWindow::clickHeader(const std::string& column)
{
    return mServerList->clickHeader(column);
}

void ServerBrowserWindow::clickFilterCheck()
{
    mFilterCheck->toggle();
}

bool ServerBrowserWindow::clickRefresh()
{
    if (!mButtonRefresh->getEnabled())
        return false;
    onRefreshClicked(mButtonRefresh);
    return true;
}

void ServerBrowserWindow::onRefreshClicked(MyGUI::Widget* /*sender*/)
{
    if (mQueryRunning) // Refresh is greyed while a query runs (F5 too)
        return;
    mError.clear();
    refresh();
}

void ServerBrowserWindow::onJoinClicked(MyGUI::Widget* /*sender*/)
{
    const ServerEntry* sd = selectedEntry();
    if (sd != nullptr)
        doConnect(sd->addr);
}

void ServerBrowserWindow::onDirectJoinClicked(MyGUI::Widget* /*sender*/)
{
    clickDirectJoin();
}

void ServerBrowserWindow::onDirectFavoriteClicked(MyGUI::Widget* /*sender*/)
{
    clickDirectFavorite();
}

void ServerBrowserWindow::onDirectTestClicked(MyGUI::Widget* /*sender*/)
{
    clickDirectTest();
}

static std::string trimmed(const std::string& text)
{
    const size_t first = text.find_first_not_of(" \t");
    if (first == std::string::npos)
        return "";
    return text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

std::string ServerBrowserWindow::directAddress() const
{
    const std::string host = trimmed(mEditHost->getCaption().asUTF8());
    const std::string port = trimmed(mEditPort->getCaption().asUTF8());
    if (host.empty() || host.find(':') != std::string::npos || !allDigits(port))
        return "";
    const int value = std::atoi(port.c_str());
    if (value <= 0 || value > 65535)
        return "";
    return host + ":" + std::to_string(value);
}

void ServerBrowserWindow::setDirectAddress(const std::string& addr)
{
    std::string host;
    unsigned short port;
    if (splitAddress(trimmed(addr), host, port))
    {
        mEditHost->setCaption(host);
        mEditPort->setCaption(std::to_string(port));
    }
    else
        mEditHost->setCaption(trimmed(addr));
    onDirectEditChanged(nullptr);
}

void ServerBrowserWindow::onDirectEditChanged(MyGUI::EditBox* /*sender*/)
{
    // "host:port" typed or pasted in the address field goes to both fields
    const std::string text = mEditHost->getCaption().asUTF8();
    const size_t colon = text.rfind(':');
    if (colon != std::string::npos && colon > 0 && allDigits(text.substr(colon + 1)))
    {
        mEditPort->setCaption(text.substr(colon + 1));
        mEditHost->setCaption(text.substr(0, colon));
    }
    // the buttons need a server address; an earlier answer no longer describes the fields
    const std::string addr = directAddress();
    mButtonDirectTest->setEnabled(!addr.empty());
    mButtonDirectJoin->setEnabled(!addr.empty());
    mButtonDirectFavorite->setEnabled(!addr.empty() && !isFavorite(addr));
    mButtonDirectFavorite->setCaption(!addr.empty() && isFavorite(addr) ? tr("BrowserInFavourites") : tr("AddToFavourites"));
    if (mTestState != TestState::Running && !mTestAddr.empty() && addr != mTestAddr)
    {
        mTestState = TestState::Idle;
        mTestAddr.clear();
    }
    updateDirectTest();
}

void ServerBrowserWindow::onDirectEditAccept(MyGUI::EditBox* /*sender*/)
{
    clickDirectJoin(); // Enter in a field joins
}

bool ServerBrowserWindow::clickDirectTest()
{
    const std::string addr = directAddress();
    if (addr.empty())
    {
        showError(tr("BrowserBadAddress"));
        return false;
    }
    if (mDirectTest && mDirectTest->running)
        return true; // the answer comes in less than 2 s; a new test then
    std::string host;
    unsigned short port;
    splitAddress(addr, host, port);
    mError.clear();
    mTestAddr = addr;
    mTestState = TestState::Running;
    // a new state per test: the thread may end after the browser is destroyed
    mDirectTest = std::make_shared<DirectTestState>();
    std::shared_ptr<DirectTestState> state = mDirectTest;
    state->addr = addr;
    state->running = true;
    LOG_MESSAGE_SIMPLE(ClientExtension::traceLevel(), "Server browser: testing %s", addr.c_str());
    BackgroundTasks::run([state, host, port]() {
        std::map<std::string, std::string> answers;
        const auto pings = MasterQuery::pingServers({ { host, port } }, &answers);
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            const auto ping = pings.find(state->addr);
            state->ping = ping != pings.end() ? ping->second : -1;
            const auto answer = answers.find(state->addr);
            state->answer = answer != answers.end() ? answer->second : std::string();
        }
        state->done = true;
        state->running = false;
    });
    updateDirectTest();
    updateStatus();
    return true;
}

void ServerBrowserWindow::clickDirectJoin()
{
    const std::string addr = directAddress();
    if (addr.empty())
        showError(tr("BrowserBadAddress"));
    else
        doConnect(addr);
}

bool ServerBrowserWindow::clickDirectFavorite()
{
    const std::string addr = directAddress();
    if (addr.empty())
    {
        showError(tr("BrowserBadAddress"));
        return false;
    }
    const bool added = addFavorite(addr);
    onDirectEditChanged(nullptr); // the button says it is in the favourites
    return added;
}

bool ServerBrowserWindow::clickRecent(size_t index)
{
    if (index >= mRecent.size())
        return false;
    const std::string addr = mRecent[index];
    mRecentList->setSelectedKey(addr);
    onRecentSelected(mRecentList, addr);
    return true;
}

void ServerBrowserWindow::onRecentSelected(Tes3mpRowList* /*sender*/, const std::string& addr)
{
    setDirectAddress(addr);
    clickDirectTest();
}

void ServerBrowserWindow::onRecentActivated(Tes3mpRowList* /*sender*/, const std::string& addr)
{
    setDirectAddress(addr);
    clickDirectJoin();
}

void ServerBrowserWindow::addRecent(const std::string& addr)
{
    mRecent.erase(std::remove(mRecent.begin(), mRecent.end(), addr), mRecent.end());
    mRecent.insert(mRecent.begin(), addr);
    if (mRecent.size() > MAX_RECENT)
        mRecent.resize(MAX_RECENT);
    savePreferences();
    populateRecent();
}

void ServerBrowserWindow::populateRecent()
{
    std::vector<Tes3mpRowList::Row> rows;
    for (const std::string& addr : mRecent)
    {
        Tes3mpRowList::Row row;
        row.key = addr;
        row.cells.resize(RECENT_COLUMNS.size());
        row.cells[0].text = addr;
        // the name when the server is listed or was tested
        for (const ServerEntry& sd : mServers)
            if (sd.addr == addr && !sd.version.empty())
                row.cells[1].text = sd.queryData.GetName();
        if (mTestState == TestState::Answered && mTestAddr == addr)
            row.cells[1].text = mTestEntry.queryData.GetName();
        rows.push_back(std::move(row));
    }
    const std::string selected = mRecentList->getSelectedIndex() >= 0 ? mRecentList->getSelectedKey() : std::string();
    mRecentList->setRows(std::move(rows));
    mRecentList->setSelectedKey(selected);
    mRecentEmpty->setVisible(mRecent.empty());
}

// the answer of the test in its box
void ServerBrowserWindow::updateDirectTest()
{
    const ServerEntry& sd = mTestEntry;
    const bool answered = mTestState == TestState::Answered;
    for (MyGUI::TextBox* box : { mTestVersion, mTestCompat, mTestPlayers, mTestPassword, mTestPing })
        box->setCaption("");
    mButtonTestDetails->setEnabled(answered);
    switch (mTestState)
    {
        case TestState::Idle:
            setCardLine(mTestTitle, tr("BrowserTestIdle"));
            return;
        case TestState::Running:
            setCardLine(mTestTitle, tr("BrowserTestRunning", { { "address", mTestAddr } }));
            return;
        case TestState::Silent:
            setCardLine(mTestTitle, tr("BrowserTestSilent", { { "address", mTestAddr } }));
            setCardLine(mTestCompat, tr("BrowserTestSilentHint"));
            mTestCompat->setTextColour(COLOUR_INCOMPATIBLE);
            return;
        case TestState::Answered:
            break;
    }
    std::string name = sd.queryData.GetName();
    setCardLine(mTestTitle, (name.empty() ? tr("Unnamed") : name) + "  (" + mTestAddr + ")");
    std::string version = sd.version.empty() ? tr("Unknown") : sd.version;
    if (sd.protocol >= 0)
        version += tr("VersionProtocol", { { "protocol", std::to_string(sd.protocol) } });
    setCardLine(mTestVersion, version);
    setCardLine(mTestCompat, compatibilityText(sd));
    mTestCompat->setTextColour(sd.version.empty() ? COLOUR_UNKNOWN : (sd.compatible ? COLOUR_COMPATIBLE : COLOUR_INCOMPATIBLE));
    mTestPlayers->setCaption(sd.queryData.GetMaxPlayers() > 0 || sd.queryData.GetPlayers() > 0
        ? std::to_string(sd.queryData.GetPlayers()) + " / " + std::to_string(sd.queryData.GetMaxPlayers()) + (isFull(sd) ? tr("FullSuffix") : "")
        : tr("Unknown"));
    mTestPlayers->setTextColour(isFull(sd) ? COLOUR_INCOMPATIBLE : mCardPlayersColour);
    mTestPassword->setCaption(sd.queryData.GetPassword() ? tr("Yes") : tr("No"));
    mTestPing->setCaption(sd.ping >= 0 ? std::to_string(sd.ping) + " ms" : "---");
}

void ServerBrowserWindow::onTestDetailsClicked(MyGUI::Widget* /*sender*/)
{
    if (mTestState != TestState::Answered)
        return;
    const ServerEntry& sd = mTestEntry;
    ServerDetails known;
    known.name = sd.queryData.GetName();
    known.description = sd.description;
    known.version = sd.version;
    known.protocol = sd.protocol;
    known.maxPlayers = sd.queryData.GetMaxPlayers();
    known.passworded = sd.queryData.GetPassword() != 0;
    LOG_MESSAGE_SIMPLE(ClientExtension::traceLevel(), "Server browser: details of %s", mTestAddr.c_str());
    mDetailsWindow->open(mTestAddr, known, sd.queryData.GetPlayers(), sd.protocol >= 0);
}

std::string ServerBrowserWindow::describeDirect() const
{
    static const char* STATES[] = { "idle", "running", "answered", "silent" };
    std::ostringstream out;
    out << "direct=\"" << directAddress() << "\" directfields=\"" << mEditHost->getCaption().asUTF8() << "|"
        << mEditPort->getCaption().asUTF8() << "\" directtest=" << STATES[static_cast<int>(mTestState)]
        << " testaddr=\"" << mTestAddr << "\" testresult=\"" << mTestTitle->getCaption().asUTF8() << "|"
        << mTestVersion->getCaption().asUTF8() << "|" << mTestCompat->getCaption().asUTF8() << "|"
        << mTestPlayers->getCaption().asUTF8() << "|" << mTestPassword->getCaption().asUTF8() << "|"
        << mTestPing->getCaption().asUTF8() << "\" directbuttons=" << (mButtonDirectTest->getEnabled() ? 1 : 0)
        << (mButtonDirectJoin->getEnabled() ? 1 : 0) << (mButtonDirectFavorite->getEnabled() ? 1 : 0)
        << " directfavat=" << mButtonDirectFavorite->getLeft() << "," << mButtonDirectFavorite->getTop()
        << " testdetailsat=" << mButtonTestDetails->getLeft() << "," << mButtonTestDetails->getTop()
        << " filtervisible=" << (mFilterCheck->getVisible() ? 1 : 0) << " recent=";
    for (size_t i = 0; i < mRecent.size(); ++i)
        out << (i ? "," : "") << mRecent[i];
    out << " recentnames=\"";
    for (size_t r = 0; r < mRecentList->getRowCount(); ++r)
        out << (r ? "," : "") << mRecentList->getRow(r).cells[1].text;
    out << "\"";
    return out.str();
}

void ServerBrowserWindow::onCancelClicked(MyGUI::Widget* /*sender*/)
{
    cancel();
}

void ServerBrowserWindow::cancel()
{
    // back to the main menu (single player possible, Quit is there), not out of the game
    mConnectDialog->close();
    mDetailsWindow->close();
    setVisible(false);
    MWBase::WindowManager* windowManager = MWBase::Environment::get().getWindowManager();
    if (MWBase::Environment::get().getStateManager()->getState() == MWBase::StateManager::State_NoGame
        && !windowManager->containsMode(MWGui::GM_MainMenu))
        windowManager->pushGuiMode(MWGui::GM_MainMenu);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: cancelled, back to the main menu");
}

void ServerBrowserWindow::onFavoriteClicked(MyGUI::Widget* /*sender*/)
{
    const ServerEntry* sd = selectedEntry();
    if (sd == nullptr)
        return;
    const std::string addr = sd->addr;
    if (sd->favorite)
        removeFavorite(addr);
    else
        addFavorite(addr);
}

void ServerBrowserWindow::onFilterChanged(Tes3mpCheckBox* /*sender*/, bool checked)
{
    setShowIncompatible(checked);
    savePreferences();
}

bool ServerBrowserWindow::addFavorite(const std::string& addr)
{
    std::string host;
    unsigned short port;
    if (!splitAddress(addr, host, port))
    {
        showError(tr("BrowserNotAddress", { { "address", addr } }));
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

bool ServerBrowserWindow::removeFavorite(const std::string& addr)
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

std::string ServerBrowserWindow::sortText() const
{
    // the sort is the list's (never unsorted)
    return mServerList->getSortKey() + (mServerList->getSortAscending() ? ":asc" : ":desc");
}

bool ServerBrowserWindow::setSort(const std::string& column, bool ascending)
{
    const bool known = std::any_of(COLUMNS.begin(), COLUMNS.end(), [&](const Tes3mpRowList::Column& c) { return c.key == column; });
    if (!known && column != "default")
        return false;
    mServerList->setSort(known ? column : std::string(), ascending); // "default": the list's default sort
    updateSelection();
    return true;
}

void ServerBrowserWindow::onSortChanged(Tes3mpRowList* /*sender*/, const std::string& /*column*/, bool /*ascending*/)
{
    // Already sorted by the list
    savePreferences();
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: sorted by %s", sortText().c_str());
}

void ServerBrowserWindow::setShowIncompatible(bool show)
{
    mShowIncompatible = show;
    mFilterCheck->setChecked(show);
    populateList();
}

std::string ServerBrowserWindow::describeConnectDialog() const
{
    const gui::PromptDialog& dialog = *mConnectDialog;
    if (!dialog.isOpen())
        return "dialog=none";
    const gui::PromptDialog::Options& options = dialog.getOptions();
    std::string message = options.message;
    std::replace(message.begin(), message.end(), '\n', ' ');
    const std::string focus = dialog.focusedPart();
    std::ostringstream out;
    out << "dialog=" << (options.input ? "password" : "error") << " dialogtitle=\"" << options.title
        << "\" dialogtext=\"" << message << "\" masked=" << (options.masked ? 1 : 0)
        << " typed=" << dialog.getInput().size() << " focus=" << (focus == "input" ? "password" : focus)
        << " dialogcode=" << (mConnectErrorCode.empty() ? "-" : mConnectErrorCode)
        << " remember=" << (options.check.empty() ? "none" : dialog.getChecked() ? "1" : "0");
    return out.str();
}

std::string ServerBrowserWindow::describe() const
{
    std::ostringstream out;
    out << "visible=" << (isVisible() ? 1 : 0)
        << " mainmenu=" << (MWBase::Environment::get().getWindowManager()->containsMode(MWGui::GM_MainMenu) ? 1 : 0)
        << " querying=" << (mQueryRunning ? 1 : 0) << " pinging=" << (mPing->running ? 1 : 0)
        << " incompatible=" << (mShowIncompatible ? "shown" : "hidden") << " sort=" << sortText() << " tab=" << tabName(mTab)
        << " listed=" << mListed.size() << "/" << mServers.size() << " favorites=";
    for (size_t i = 0; i < mFavorites.size(); ++i)
        out << (i ? "," : "") << mFavorites[i];
    out << " status=\"" << mStatusText << "\"";
    // wait shown during a query, Refresh greyed, lit rows, window size fitted to the screen
    const MyGUI::IntSize size = mMainWidget->getSize();
    out << " refreshing=" << (mStatusText.rfind(tr("BrowserRefreshing"), 0) == 0 ? 1 : 0)
        << " refreshbutton=" << (mButtonRefresh->getEnabled() ? 1 : 0) << " stripes=" << mServerList->getStripeCount()
        << " size=" << size.width << "x" << size.height << " listwidth=" << mServerList->getWidth()
        << " cardleft=" << mCard->getLeft() << " " << describeCardButtons()
        << " rowsinset=" << mServerList->getRowsInset() << " characterwindow="
        << (mCharacterDialog->isOpen() ? "\"" + mCharacterDialog->getName() + "\"" : std::string("closed"));
    // widgets as shown (check box, headers, row selected in the list)
    out << " check=" << (mFilterCheck->getChecked() ? 1 : 0) << " headers=\"" << mServerList->describeHeaders()
        << "\" listselected=\"" << (mServerList->getSelectedIndex() >= 0 ? mServerList->getSelectedKey() : "") << "\"";
    // selection and card (address, version, compatibility as shown)
    out << " selected=\"" << mSelectedAddr << "\" card=\"" << mCardName->getCaption().asUTF8() << "|"
        << mCardAddress->getCaption().asUTF8() << "|" << mCardVersion->getCaption().asUTF8() << "|"
        << mCardCompat->getCaption().asUTF8() << "\" join=" << (mButtonJoin->getEnabled() ? 1 : 0)
        << " cardmodded=\"" << mCardModded->getCaption().asUTF8() << "\"";
    // description in the card, empty list explained, master server answer
    out << " carddescription=\"" << oneLine(mCardDescription->getOnlyText().asUTF8()) << "\" empty=\""
        << oneLine(mEmptyLabel->getVisible() ? mEmptyLabel->getCaption().asUTF8() : "") << "\" master="
        << (!mMasterConfigured ? "none" : mMasterAnswered ? "1" : "0");
    out << " cardlanguage=\"" << mCardLanguage->getCaption().asUTF8() << "\" cardcut="
        << (mCardCompat->getNeedMouseFocus() || mCardLanguage->getNeedMouseFocus() ? 1 : 0);
    // password or error window over the browser
    out << " " << describeConnectDialog() << " " << mDetailsWindow->describe()
        << " statusred=" << (!mError.empty() || (mTab == Tab::Internet && !mQueryRunning && isRefreshFailed()) ? 1 : 0)
        << " statuscut=" << (MyGUI::TextIterator::getOnlyText(mStatusLabel->getCaption()).asUTF8() != mStatusText ? 1 : 0) // one line, "..."
        << " " << describeDirect();
    // Rows as shown (sorted by the list)
    for (size_t r = 0; r < mServerList->getRowCount(); ++r)
    {
        const Tes3mpRowList::Row& row = mServerList->getRow(r);
        const auto found = std::find_if(mServers.begin(), mServers.end(), [&](const ServerEntry& e) { return e.addr == row.key; });
        if (found == mServers.end())
            continue;
        const ServerEntry& sd = *found;
        out << " | " << sd.addr << " name=\"" << sd.queryData.GetName() << "\" version=" << (sd.version.empty() ? "?" : sd.version)
            << " protocol=" << sd.protocol << " compatible=" << (sd.compatible ? 1 : 0) << " favorite=" << (sd.favorite ? 1 : 0)
            << " max=" << sd.queryData.GetMaxPlayers() << " shown=" << row.cells[COL_VERSION].text
            << " local=" << (isLocalAddress(sd.addr) ? 1 : 0) << " offline=" << (sd.offline ? 1 : 0)
            << " ping=" << row.cells[COL_PING].text;
        // icons and colours as shown, description
        std::string icons;
        for (const Tes3mpRowList::Cell& cell : row.cells)
            if (!cell.icon.empty())
                icons += (icons.empty() ? "" : ",") + iconName(cell.icon);
        out << " players=" << row.cells[COL_PLAYERS].text << " full=" << (row.cells[COL_PLAYERS].colour ? 1 : 0)
            << " icons=" << (icons.empty() ? "-" : icons) << " description=\"" << oneLine(sd.description) << "\""
            << " versionat=" << mServerList->getCellTextLeft(r, COL_VERSION); // left of the version text in its row
    }
    return out.str();
}

void ServerBrowserWindow::doConnect(const std::string& addr)
{
    std::string host;
    unsigned short port;
    if (!splitAddress(addr, host, port))
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR,
            "ServerBrowserWindow::doConnect: invalid address '%s'", addr.c_str());
        showError(tr("BrowserNotAddress", { { "address", addr } }));
        return;
    }

    if (needsPassword(addr) && ServerPasswords::find(addr).empty())
    {
        lookUpHost(addr, [this, addr](const std::string& ip) {
            if (knownServerPassword(addr, ip).empty())
                askPassword(addr);
            else
                connectWith(addr, "");
        });
        return;
    }
    connectWith(addr, "");
}

void ServerBrowserWindow::connectWith(const std::string& addr, const std::string& password)
{
    askCharacter(addr, password);
}

void ServerBrowserWindow::askCharacterAt(const std::string& addr, const std::string& name, const std::string& message)
{
    if (!message.empty())
    {
        mError = oneLine(connectionErrorCode(message) + " : " + shownError(message));
        updateStatus();
        // refused for its mods: the character is not the matter, the mods and their links are shown instead
        if (showRequiredMods(connectionErrorCode(message) + " : " + tr(connectionErrorKind(message).title)))
            return;
        // nor for its data files: the error window
        if (isDataFilesRefusal(message) || isGameLanguageRefusal(message))
        {
            reportError(message, false);
            return;
        }
    }
    askCharacter(addr, "", name, message.empty() ? message : shownError(message));
}

void ServerBrowserWindow::playCharacter(
    const std::string& addr, const std::string& account, const std::string& serverPassword)
{
    std::string host;
    unsigned short port;
    if (serverPassword.empty() && needsPassword(addr) && ServerPasswords::find(addr).empty()
        && !Main::hasServerPassword() && splitAddress(addr, host, port))
    {
        lookUpHost(addr, [this, addr, account](const std::string& ip) {
            if (knownServerPassword(addr, ip).empty())
                askPassword(addr, account);
            else
                signInCharacter(addr, account, "");
        });
        return;
    }
    signInCharacter(addr, account, serverPassword);
}

void ServerBrowserWindow::signInCharacter(
    const std::string& addr, const std::string& account, const std::string& serverPassword)
{
    KnownCharacter character;
    const std::string hash = CharacterRegistry::find(addr, account, character)
        ? CharacterRegistry::keptPasswordHash(character) : std::string();
    if (hash.empty())
    {
        askCharacter(addr, serverPassword, account);
        return;
    }
    // its kept password: signed in at once, kept again once accepted
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: %s on %s signed in with its kept password",
        account.c_str(), addr.c_str());
    CharacterRegistry::setPending(addr, serverNameOf(addr), true);
    mCharacterDialog->setRemember(true); // asked again (password changed on the server): still offered to keep
    Main::setSignInHash(account, BaseSystem::IntentResume, hash);
    connectNow(addr, serverPassword, account);
}

void ServerBrowserWindow::rejoin(const std::string& addr, const ContentAdjust::SignIn& signIn)
{
    const std::string typedPassword = signIn.serverPasswordTyped ? signIn.serverPassword : std::string();
    sRememberPasswordAddr = signIn.keepServerPassword ? addr : std::string();
    if (signIn.passwordHash.empty())
    {
        askCharacter(addr, typedPassword, signIn.character, "", signIn.newCharacter);
        return;
    }
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: %s on %s signed in as before the restart",
        signIn.character.c_str(), addr.c_str());
    CharacterRegistry::setPending(addr, serverNameOf(addr), true);
    mCharacterDialog->setRemember(true); // asked again: still offered to keep
    Main::setSignInHash(signIn.character, signIn.newCharacter ? BaseSystem::IntentCreate : BaseSystem::IntentResume,
        signIn.passwordHash);
    connectNow(addr, typedPassword, signIn.newCharacter ? std::string() : signIn.character);
}

std::string ServerBrowserWindow::serverNameOf(const std::string& addr) const
{
    for (const ServerEntry& sd : mServers)
        if (sd.addr == addr)
            return sd.queryData.GetName();
    for (const KnownCharacter& known : CharacterRegistry::list())
        if (known.isOn(addr) && !known.server.empty())
            return known.server;
    return std::string();
}

// the character of the player on this server, before the connection; the password is hashed at once by LocalSystem
void ServerBrowserWindow::askCharacter(const std::string& addr, const std::string& password, const std::string& name,
    const std::string& message, bool newCharacter)
{
    mConnectDialog->close();
    mDetailsWindow->close();
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: character asked for %s", addr.c_str());
    gui::CharacterDialog::Chosen chosen = [this, addr, password](gui::CharacterDialog::Choice choice,
                                               const std::string& name, const std::string& characterPassword)
    {
        if (mCharacterDialog->usedKeptPassword())
        {
            // a character of the list with its kept password: signed in at once, kept again once accepted
            KnownCharacter character;
            const std::string hash = CharacterRegistry::find(addr, name, character)
                ? CharacterRegistry::keptPasswordHash(character) : std::string();
            if (hash.empty())
            {
                askCharacterAt(addr, name, "");
                return;
            }
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: %s on %s signed in with its kept password",
                name.c_str(), addr.c_str());
            CharacterRegistry::setPending(addr, serverNameOf(addr), true);
            Main::setSignInHash(name, BaseSystem::IntentResume, hash);
            connectNow(addr, password);
            return;
        }
        CharacterRegistry::setPending(addr, serverNameOf(addr), mCharacterDialog->getRemember());
        Main::setSignIn(name,
            choice == gui::CharacterDialog::Choice::Create ? BaseSystem::IntentCreate : BaseSystem::IntentResume,
            characterPassword);
        connectNow(addr, password);
    };
    gui::CharacterDialog::Cancelled cancelled
        = [addr]() { LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: character cancelled for %s", addr.c_str()); };

    // the characters this computer knows on this server, newest first: chosen in a list, unless a name is given
    std::vector<gui::CharacterDialog::Known> known;
    if (name.empty() && !newCharacter)
        for (const KnownCharacter& character : CharacterRegistry::list())
            if (character.isOn(addr) && !character.account.empty())
                known.push_back({ character.account, !CharacterRegistry::keptPasswordHash(character).empty(),
                    character.name, character.level, character.className, character.cell, character.time });
    if (!known.empty())
    {
        mCharacterDialog->openList(tr("CharacterTitle"), message.empty() ? tr("CharacterListMessage") : message,
            known, std::move(chosen), std::move(cancelled));
        return;
    }
    mCharacterDialog->open(tr("CharacterTitle"),
        message.empty() ? tr(newCharacter ? "CharacterNewMessage" : "CharacterMessage") : message, name, false,
        newCharacter ? gui::CharacterDialog::Choice::Create : gui::CharacterDialog::Choice::Resume, std::move(chosen),
        std::move(cancelled), newCharacter);
    if (CharacterRegistry::isPendingKept(addr))
        mCharacterDialog->setRemember(true); // asked again after a failed join
}

// the server asks the password again (wrong password): its reason in a window, then the password alone, sent on
// the connection kept open; Cancel closes it
void ServerBrowserWindow::signInAgain(const std::string& addr, const std::string& reason)
{
    const LocalSystem* system = Main::get().getLocalSystem();
    const std::string name = system->playerName;
    const gui::CharacterDialog::Choice choice = system->connectIntent == BaseSystem::IntentCreate
        ? gui::CharacterDialog::Choice::Create : gui::CharacterDialog::Choice::Resume;
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: sign-in asked again: %s", reason.c_str());
    CharacterRegistry::dropPassword(addr, name); // a kept password, if it was this one, is wrong now
    // a refusal of an earlier try is no longer the state of this connection
    mError.clear();
    updateStatus();
    gui::PromptDialog::Options options;
    options.title = connectionErrorCode(reason) + " : " + tr("ErrorSignInRefused");
    options.message = readableError(shownError(reason));
    mConnectErrorCode = connectionErrorCode(reason);
    mConnectDialog->open(options, nullptr,
        [this, addr, reason, name, choice]()
        {
            if (!isVisible() || !Main::isSignInRetry())
                return;
            mCharacterDialog->open(tr("CharacterTitle"), shownError(reason) + tr("CharacterTypePasswordAgain"), name, true, choice,
                [this, addr](gui::CharacterDialog::Choice, const std::string&, const std::string& characterPassword)
                {
                    CharacterRegistry::setPending(addr, serverNameOf(addr), mCharacterDialog->getRemember());
                    if (Main::startRetrySignIn(characterPassword))
                        startJoining(addr, "");
                    else
                    {
                        std::string error = Main::get().getNetworking()->getLastError();
                        Main::get().getNetworking()->setLastError("");
                        reportError(error.empty() ? "Connection failed. Check the address and try again." : error); // English: read for its code
                    }
                },
                []()
                {
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: sign-in cancelled");
                    Main::get().getNetworking()->disconnect();
                });
        });
}

void ServerBrowserWindow::onConnected(const std::string& addr, const std::string& password)
{
    // Accepted without a password: an older refusal no longer says that this server asks for one
    if (password.empty())
        sPasswordRefused.erase(addr);
    addRecent(addr);
    // sNewGamePending is now set; engine.cpp render loop will call newGame()
    setVisible(false);
}

void ServerBrowserWindow::connectNow(
    const std::string& addr, const std::string& typedPassword, const std::string& playedAccount)
{
    std::string host;
    unsigned short port;
    if (!splitAddress(addr, host, port))
        return;
    mError.clear();
    mErrorInWindow = false;
    mConnectDialog->close();
    mDetailsWindow->close();
    sLastJoinAddr = addr;
    sLastPlayedAccount = playedAccount;
    ServerPasswords::setPending(addr, typedPassword, sRememberPasswordAddr == addr); // once accepted
    lookUpHost(addr, [this, addr, host, port, typedPassword](const std::string& ip) {
        const std::string password = typedPassword.empty() ? knownServerPassword(addr, ip) : typedPassword;
        if (typedPassword.empty() && !password.empty())
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: %s joined with its %s server password", addr.c_str(),
                ServerPasswords::isKept(addr) || ServerPasswords::isKept(resolvedAddress(addr, ip)) ? "kept" : "last typed");
        Main::startConnectTo(host, port, password, ip);
        startJoining(addr, password);
    });
}

void ServerBrowserWindow::lookUpHost(const std::string& addr, std::function<void(const std::string& ip)> found)
{
    std::string host;
    unsigned short port;
    if (!splitAddress(addr, host, port))
        return;
    mHostLookup.reset(); // one at a time
    // no name to look up: an IP address, or localhost as RakNet knows it
    if (!RakNet::NonNumericHostString(host.c_str()) || Misc::StringUtils::ciStartsWith(host, "localhost"))
    {
        found(MasterQuery::resolvedHost(host));
        return;
    }
    // the thread owns a share of the state, never the window
    std::shared_ptr<HostLookup> lookup = std::make_shared<HostLookup>();
    mHostLookup = lookup;
    mHostFound = std::move(found);
    mJoining = true;
    mJoiningAddr = addr;
    mJoiningPassword.clear();
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: looking up %s", host.c_str());
    showConnecting(addr);
    BackgroundTasks::run([lookup, host]() {
        std::string ip = MasterQuery::resolvedHost(host);
        if (ip == host) // unknown
            ip.clear();
        {
            std::lock_guard<std::mutex> lock(lookup->mutex);
            lookup->ip = std::move(ip);
        }
        lookup->done = true;
    });
}

void ServerBrowserWindow::stepHostLookup()
{
    if (!mHostLookup->done)
        return;
    std::string ip;
    {
        std::lock_guard<std::mutex> lock(mHostLookup->mutex);
        ip = mHostLookup->ip;
    }
    mHostLookup.reset();
    const std::function<void(const std::string&)> found = std::move(mHostFound);
    mHostFound = nullptr;
    mJoining = false;
    mConnectDialog->close();
    if (ip.empty())
        reportError("Connection failed. The server may be offline or a firewall is blocking the connection."); // English: read for its code
    else
        found(ip);
}

// The connection goes on at each frame behind the Connecting window, whose button cancels it
void ServerBrowserWindow::startJoining(const std::string& addr, const std::string& password)
{
    mJoining = true;
    mJoiningAddr = addr;
    mJoiningPassword = password;
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: connecting to %s", addr.c_str());
    showConnecting(addr);
    stepJoining();
}

void ServerBrowserWindow::showConnecting(const std::string& addr)
{
    const std::string name = serverNameOf(addr);
    gui::PromptDialog::Options options;
    options.title = tr("ConnectingTitle");
    options.message = tr("ConnectingMessage", { { "server", name.empty() ? addr : name } });
    options.okCaption = tr("ConnectingCancel");
    mConnectErrorCode.clear();
    mConnectDialog->open(options, nullptr, [this]() { cancelJoining(); });
}

void ServerBrowserWindow::cancelJoining()
{
    if (!mJoining)
        return;
    mJoining = false;
    mHostLookup.reset(); // its thread ends alone
    mHostFound = nullptr;
    mConnectDialog->close();
    Main::cancelConnecting();
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: connection to %s cancelled", mJoiningAddr.c_str());
    updateStatus();
}

void ServerBrowserWindow::finishJoining()
{
    while (mJoining)
    {
        RakSleep(10);
        stepJoining();
    }
}

void ServerBrowserWindow::stepJoining()
{
    if (!mJoining)
        return;
    if (mHostLookup)
    {
        stepHostLookup();
        return;
    }
    const Main::ConnectProgress progress = Main::stepConnecting();
    if (progress == Main::ConnectProgress::Pending)
        return;
    mJoining = false;
    mConnectDialog->close();
    const std::string addr = mJoiningAddr;
    if (progress == Main::ConnectProgress::Joined)
        onConnected(addr, mJoiningPassword);
    else if (progress == Main::ConnectProgress::Retry)
        signInAgain(addr, Main::get().getNetworking()->getLastError());
    else
    {
        // the reason given by Networking (version, not one of our servers, full, unreachable...)
        std::string error = Main::get().getNetworking()->getLastError();
        Main::get().getNetworking()->setLastError(""); // shown once, not again by the next refresh
        if (error.empty())
            error = "Connection failed. Check the address and try again.";
        // A server that is not ours does not give its version at the connection: the one it announced, if listed
        const VersionCheck::Info own = VersionCheck::own();
        for (const ServerEntry& sd : mServers)
            if (sd.addr == addr && !sd.version.empty() && sd.version != own.version)
                error += SERVER_ANNOUNCES + sd.version + ".";
        reportError(error);
    }
}

bool ServerBrowserWindow::pingNow()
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

void ServerBrowserWindow::startPingRefresh()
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

    // the thread owns a share of the state, never the browser, which may be destroyed before it ends
    std::shared_ptr<PingState> state = mPing;
    state->running = true;
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_VERBOSE, "Server browser: ping refresh of %d server(s)", (int) targets.size());
    BackgroundTasks::run([state, targets]() {
        auto pings = MasterQuery::pingServers(targets);
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->results = std::move(pings);
        }
        state->done = true;
        state->running = false;
        if (state->closed)
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: ping refresh ended after the browser was closed, results dropped");
    });
}

void ServerBrowserWindow::onFrame(float dt)
{
    // recentred when the game window size changes
    const MyGUI::IntSize viewSize = MyGUI::RenderManager::getInstance().getViewSize();
    if (viewSize != mViewSize)
    {
        mViewSize = viewSize;
        fitToScreen();
        placeCardButtons(); // Join moved with the card
        updateStatus(); // cut again at the new width
    }
    stepJoining();
    stepInstalledFiles();
    stepPreparation();
    // an error read and closed no longer hides the state of the list
    if (mErrorInWindow && !mConnectDialog->isOpen())
    {
        mErrorInWindow = false;
        mError.clear();
        updateStatus();
    }
    updateRefreshing(dt);
    pollModQueries();

    if (mQuery && mQuery->done)
    {
        mQueryRunning = false;
        mPingTimer = 0.f;
        {
            std::lock_guard<std::mutex> lock(mQuery->mutex);
            mServers = std::move(mQuery->servers);
            mMasterAnswered = mQuery->masterAnswered;
        }
        mQuery.reset();
        if (mMasterAnswered) // else the time of the last list received
            mUpdatedAt = clockText();
        mModCountsAsked.clear(); // asked again for the selected server, the former answer shown until then
        populateList(true);
        updateRefreshing(0.f);
        populateRecent(); // names of the recent servers listed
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
        populateList(true);
    }

    if (mDirectTest && mDirectTest->done)
    {
        mDirectTest->done = false;
        std::string answerText;
        int ping;
        {
            std::lock_guard<std::mutex> lock(mDirectTest->mutex);
            answerText = mDirectTest->answer;
            ping = mDirectTest->ping;
        }
        // the answer read as the list reads it
        PingAnswer answer;
        if (mDirectTest->addr == mTestAddr && !answerText.empty() && parsePingAnswer(answerText, answer))
        {
            ServerEntry entry;
            entry.addr = mTestAddr;
            entry.ping = ping;
            entry.version = answer.version;
            entry.protocol = answer.protocol;
            entry.queryData.SetName(answer.name.c_str());
            entry.queryData.SetMaxPlayers(std::max(0, answer.maxPlayers));
            entry.queryData.SetPlayers(std::max(0, answer.players));
            entry.queryData.SetPassword(answer.passworded > 0 ? 1 : 0);
            entry.description = answer.description;
            const VersionCheck::Info own = VersionCheck::own();
            entry.compatible = entry.version == own.version
                && (entry.protocol < 0 || entry.protocol == static_cast<int>(own.protocol));
            mTestEntry = std::move(entry);
            mTestState = TestState::Answered;
        }
        else if (mDirectTest->addr == mTestAddr)
            mTestState = TestState::Silent;
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server browser: test of %s: %s", mTestAddr.c_str(),
            mTestState == TestState::Answered ? "answered" : "no answer");
        updateDirectTest();
        populateRecent();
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
