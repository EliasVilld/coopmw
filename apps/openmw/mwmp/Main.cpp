#include <cstdlib>

#include <RakSleep.h>

#include <components/openmw-mp/Utils.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/Version.hpp>

#include <components/esm3/esmwriter.hpp>
#include <components/files/configurationmanager.hpp>

#include "../mwbase/environment.hpp"

#include "../mwclass/creature.hpp"
#include "../mwclass/npc.hpp"

#include "../mwdialogue/dialoguemanagerimp.hpp"

#include "../mwgui/windowmanagerimp.hpp"

#include "../mwinput/inputmanagerimp.hpp"

#include "../mwmechanics/aitravel.hpp"
#include "../mwmechanics/creaturestats.hpp"
#include "../mwmechanics/mechanicsmanagerimp.hpp"
#include "../mwmechanics/spellcasting.hpp"

#include "../mwscript/scriptmanagerimp.hpp"

#include "../mwstate/statemanagerimp.hpp"

#include "../mwworld/cellstore.hpp"
#include "../mwworld/customdata.hpp"
#include "../mwworld/inventorystore.hpp"
#include "../mwworld/manualref.hpp"
#include "../mwworld/player.hpp"
#include "../mwworld/ptr.hpp"
#include "../mwworld/worldimp.hpp"

#include "Main.hpp"
#include "ContentAdjust.hpp"
#include "BackgroundTasks.hpp"
#include "CharacterRegistry.hpp"
#include "LuaHooks.hpp"
#include "LuaState.hpp"
#include "MapSync.hpp"
#include "GlobalScriptSync.hpp"
#include "WorldStartup.hpp"
#include "LuaCoop.hpp"
#include "Networking.hpp"
#include "LocalSystem.hpp"
#include "LocalPlayer.hpp"
#include "DedicatedPlayer.hpp"
#include "PlayerRegistry.hpp"
#include "GuiController.hpp"
#include "CellController.hpp"
#include "ActiveSpellSync.hpp"
#include "AiSync.hpp"
#include "WorldSync.hpp"
#include "RecordStore.hpp"
#include "RestSync.hpp"
#include "ServerPasswords.hpp"
#include "SkillGain.hpp"
#include "ClientExtension.hpp"
#include "ClientSettings.hpp"
#include "AiSettingSync.hpp"
#include "DispositionSync.hpp"

using namespace mwmp;

Main *Main::pMain = 0;
std::string Main::address = "";
std::string Main::serverPassword = TES3MP_DEFAULT_PASSW;
std::string Main::resourceDir = "";
std::filesystem::path Main::sUserConfigPath;
std::vector<std::string> Main::sContentFiles;
Files::Collections Main::sFileCollections;
bool Main::sNewGamePending = false;
bool Main::sPendingReturnToBrowser = false;
bool Main::sReturnShowsBrowser = true;
std::string Main::sCharacterName;
std::string Main::sCharacterPassword;
bool Main::sNewCharacter = false;
bool Main::sServerPasswordGiven = false;
std::string Main::sStartupAddress;
std::string Main::sStartupMessage;
ContentAdjust::SignIn Main::sRelaunchSignIn;

std::string Main::getResDir()
{
    return resourceDir;
}

std::filesystem::path Main::getUserConfigPath()
{
    if (!sUserConfigPath.empty())
        return sUserConfigPath;
    return Files::ConfigurationManager().getUserConfigPath();
}

Main::Main()
{
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "tes3mp started");
    mNetworking = new Networking();
    mLocalSystem = new LocalSystem();
    mLocalPlayer = new LocalPlayer();
    mGuiController = new GuiController();
    mCellController = new CellController();

    server = "mp.tes3mp.com";
    port = 25565;
    mPostInitDone = false;
    mWorldInitDone = false;
}

Main::~Main()
{
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "tes3mp stopped");
    delete mNetworking;
    delete mLocalSystem;
    delete mLocalPlayer;
    delete mCellController;
    delete mGuiController;
    PlayerRegistry::cleanUp();
}

void Main::optionsDesc(boost::program_options::options_description *desc)
{
    namespace bpo = boost::program_options;
    desc->add_options()
            ("connect", bpo::value<std::string>()->default_value(""),
                        "connect to server (e.g. --connect=127.0.0.1:25565)")
            ("password", bpo::value<std::string>()->default_value(TES3MP_DEFAULT_PASSW),
                        "connect to a secured server (e.g. --password=AnyPassword)")
            ("character", bpo::value<std::string>()->default_value(""),
                        "character to sign in with --connect (without it, the Character window asks)")
            ("character-password", bpo::value<std::string>()->default_value(""),
                        "password of --character (hashed before it is sent, never logged)")
            ("new-character", bpo::bool_switch()->default_value(false),
                        "create the character named by --character instead of resuming it");
}

void Main::configure(const boost::program_options::variables_map &variables,
    const std::filesystem::path &userConfigPath)
{
    sUserConfigPath = userConfigPath;
    Main::address = variables["connect"].as<std::string>();
    Main::serverPassword = variables["password"].as<std::string>();
    sServerPasswordGiven = !variables["password"].defaulted();
    sCharacterName = variables["character"].as<std::string>();
    sCharacterPassword = variables["character-password"].as<std::string>();
    sNewCharacter = variables["new-character"].as<bool>();
    resourceDir = variables["resources"].as<Files::MaybeQuotedPath>().string();
}

bool Main::init(std::vector<std::string> &content, Files::Collections &collections)
{
    assert(!pMain);
    pMain = new Main();

    // Multiplayer settings, kept apart from OpenMW's settings.cfg
    ClientSettings::load(getUserConfigPath(), std::filesystem::path(getResDir()) / ".." / "tes3mp-client-default.cfg");
    ClientSettings::applyLogLevel();
    sContentFiles    = content;
    sFileCollections = collections;

    sRelaunchSignIn = ContentAdjust::takeRelaunchSignIn();
    if (!sRelaunchSignIn.serverPassword.empty() && !sServerPasswordGiven)
    {
        serverPassword = sRelaunchSignIn.serverPassword;
        sServerPasswordGiven = true;
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Adjust: server password given by the relaunch");
    }
    if (!sServerPasswordGiven) // --password wins over the settings
        serverPassword = ClientSettings::getString("General", "password");
    if (serverPassword.empty())
        serverPassword = TES3MP_DEFAULT_PASSW;

    if (address.empty())
    {
        /*
            Start of tes3mp change (major)

            No --connect CLI arg provided: skip connecting here and let
            the in-game server browser handle it via connectTo().
        */
        get().mLocalSystem->serverPassword = serverPassword;
        return true;
        /* End of tes3mp change (major) */
    }

    get().mLocalSystem->serverPassword = serverPassword;
    if (sCharacterName.empty())
    {
        // No character: the main menu, then the browser on the Character window for this server
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "No --character: the Character window opens for %s", address.c_str());
        sStartupAddress = address;
        address.clear();
        return true;
    }

    size_t delimPos = address.find(':');
    pMain->server = address.substr(0, delimPos);
    pMain->port = atoi(address.substr(delimPos + 1).c_str());
    pMain->mLocalSystem->setSignIn(sCharacterName,
        sNewCharacter ? BaseSystem::IntentCreate : BaseSystem::IntentResume, sCharacterPassword);
    sCharacterPassword.clear(); // only its hash is kept
    if (sRelaunchSignIn.serverPasswordTyped)
        ServerPasswords::setPending(address, sRelaunchSignIn.serverPassword, sRelaunchSignIn.keepServerPassword);

    pMain->mNetworking->connect(pMain->server, pMain->port, content, collections);

    if (pMain->mNetworking->isConnected() && pMain->mNetworking->getSignInState() == Networking::SignInState::Accepted)
        return true;

    // Refused or wrong password: shown in the browser, on the Character window of this server
    sStartupMessage = pMain->mNetworking->getLastError();
    if (sStartupMessage.empty())
        sStartupMessage = "Connection failed. Check the address and try again.";
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Sign-in at start refused: %s", sStartupMessage.c_str());
    if (pMain->mNetworking->isConnected())
        pMain->mNetworking->disconnect();
    pMain->mNetworking->setLastError("");
    sStartupAddress = address;
    address.clear();
    return true;
}

void Main::openStartupCharacterWindow()
{
    // Once the main menu is up (first frames of the client)
    if (sStartupAddress.empty()
        || !MWBase::Environment::get().getWindowManager()->containsMode(MWGui::GM_MainMenu))
        return;
    const std::string addr = sStartupAddress;
    sStartupAddress.clear();
    if (sStartupMessage.empty() && !sRelaunchSignIn.character.empty())
        pMain->mGuiController->rejoin(addr, sRelaunchSignIn);
    else
        pMain->mGuiController->openCharacterWindow(addr, sCharacterName, sStartupMessage);
    sStartupMessage.clear();
    sRelaunchSignIn = {};
}

bool Main::connectTo(const std::string &host, unsigned short port, const std::string &password)
{
    startConnectTo(host, port, password);
    ConnectProgress progress = stepConnecting();
    while (progress == ConnectProgress::Pending)
    {
        RakSleep(10);
        progress = stepConnecting();
    }
    return progress == ConnectProgress::Joined;
}

Main::ConnectProgress Main::stepConnecting()
{
    assert(pMain);
    Networking *networking = pMain->mNetworking;
    if (networking->isConnecting())
        networking->stepConnect();
    if (networking->isConnecting())
        return ConnectProgress::Pending;
    if (!networking->isConnected())
        return ConnectProgress::Failed;
    if (networking->getSignInState() == Networking::SignInState::Retry)
        return ConnectProgress::Retry;
    sNewGamePending = true;
    return ConnectProgress::Joined;
}

void Main::cancelConnecting()
{
    assert(pMain);
    pMain->mNetworking->cancelConnect();
}

bool Main::isConnecting()
{
    return pMain != nullptr && pMain->mNetworking->isConnecting();
}

void Main::startConnectTo(const std::string &host, unsigned short port, const std::string &password,
    const std::string &resolvedIp)
{
    assert(pMain);
    pMain->server = host;
    pMain->port   = port;
    get().mLocalSystem->serverPassword = password.empty() ? serverPassword : password;
    // Reset per-connection flags so post-init and world-init run again
    pMain->mPostInitDone = false;
    pMain->mWorldInitDone = false;
    // Reset chargen state so password/chargen flow runs fresh on reconnect
    pMain->mLocalPlayer->receivedCharacter = false;
    pMain->mLocalPlayer->charGenState.currentStage = 0;
    pMain->mLocalPlayer->charGenState.endStage = 1;
    pMain->mLocalPlayer->charGenState.isFinished = false;
    pMain->mNetworking->startConnect(host, port, sContentFiles, sFileCollections, resolvedIp);
}

bool Main::hasServerPassword()
{
    return serverPassword != TES3MP_DEFAULT_PASSW;
}

void Main::setSignIn(const std::string &name, uint8_t intent, const std::string &password)
{
    assert(pMain);
    pMain->mLocalSystem->setSignIn(name, intent, password);
}

void Main::setSignInHash(const std::string &name, uint8_t intent, const std::string &hash)
{
    assert(pMain);
    pMain->mLocalSystem->setSignInHash(name, intent, hash);
}

bool Main::retrySignIn(const std::string &password)
{
    assert(pMain);
    pMain->mLocalSystem->setSignInPassword(password);
    const bool accepted = pMain->mNetworking->retrySignIn();
    if (accepted)
        sNewGamePending = true;
    return accepted;
}

bool Main::startRetrySignIn(const std::string &password)
{
    assert(pMain);
    pMain->mLocalSystem->setSignInPassword(password);
    return pMain->mNetworking->startRetrySignIn();
}

bool Main::isSignInRetry()
{
    return pMain && pMain->mNetworking->isConnected()
        && pMain->mNetworking->getSignInState() == Networking::SignInState::Retry;
}

void Main::suggestCharacterName(std::string &name)
{
    if (!pMain || !pMain->mNetworking->isConnected()
        || pMain->mNetworking->getSignInState() != Networking::SignInState::Accepted)
        return;
    // At the first stage, the name is that of an earlier character; later, the player came back to change theirs
    if (name.empty() || pMain->mLocalPlayer->charGenState.currentStage == 0)
        name = pMain->mLocalSystem->playerName;
}

bool Main::isNewGamePending()
{
    return sNewGamePending;
}

bool Main::isPostInitDone()
{
    return pMain && pMain->mPostInitDone;
}

void Main::clearNewGamePending()
{
    sNewGamePending = false;
}

bool Main::isPendingReturnToBrowser()
{
    return sPendingReturnToBrowser;
}

void Main::clearPendingReturnToBrowser()
{
    sPendingReturnToBrowser = false;
}

void Main::requestReturnToBrowser(bool showBrowser)
{
    sPendingReturnToBrowser = true;
    sReturnShowsBrowser = showBrowser;
}

void Main::showAfterReturn()
{
    assert(pMain);
    if (sReturnShowsBrowser)
        pMain->mGuiController->showServerBrowser();
    sReturnShowsBrowser = true;
}

void Main::leaveServer(MWLua::LuaManager& lua, const char* why)
{
    assert(pMain);
    const std::string capture = LuaState::finalCapture(lua);
    MapSync::finalCapture();
    const bool wasConnected = pMain->mNetworking->isConnected();
    // the character as it leaves (name, level, class, place), for My characters
    if (wasConnected && pMain->mNetworking->getSignInState() == Networking::SignInState::Accepted)
        CharacterRegistry::updateFromWorld(
            pMain->mNetworking->serverAddress().ToString(true, ':'), pMain->mLocalSystem->playerName);
    pMain->mNetworking->disconnect();
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[LEAVE] %s: final capture %s%s", why, capture.c_str(),
        wasConnected ? ", disconnected" : "");
}

void Main::resetCoopState()
{
    assert(pMain);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Back to the server browser: coop state of the previous server cleared");
    PlayerRegistry::reset();
    // The other players' markers go with them: kept, they would stay on the maps of the next session
    pMain->mGuiController->mPlayerMarkers.clear();
    pMain->mCellController->reset();
    delete pMain->mLocalPlayer;
    pMain->mLocalPlayer = new LocalPlayer();
    DispositionSync::reset();
    AiSettingSync::reset();
    LuaHooks::reset();
    LuaState::reset(); // Lua mod state of the previous server forgotten
    WorldStartup::reset();
    GlobalScriptSync::reset();
    LuaCoop::reset();
    // Pending scripted transforms would be sent for the object with the same RefNum in the next world
    WorldSync::reset();
    ActiveSpellSync::reset();
    AiSync::reset();
    RestSync::reset();
    MapSync::reset();
}

void Main::postInit()
{
    pMain->mGuiController->setupChat();
}

bool Main::isInitialized()
{
    return pMain != nullptr;
}

bool Main::isConnected()
{
    return pMain != nullptr && pMain->mNetworking->isConnected();
}

const std::string &Main::getAddress()
{
    return address;
}

void Main::destroy()
{
    assert(pMain);

    BackgroundTasks::stop();
    delete pMain;
    pMain = 0;
}

void Main::frame(float dt)
{
    // Skip all world-dependent calls when not in-game (e.g. after cleanup() on disconnect)
    if (MWBase::Environment::get().getStateManager()->getState() == MWBase::StateManager::State_NoGame)
    {
        SkillGain::clear();
        openStartupCharacterWindow();
        ClientExtension::update(dt); // the client extension is also updated in the server browser
        return;
    }

    /*
        Start of tes3mp addition

        On the first frame after the game is running, perform deferred post-init
        steps that require the world and render loop to be fully started.
    */
    if (!pMain->mPostInitDone && MWBase::Environment::get().getStateManager()->getState() == MWBase::StateManager::State_Running)
    {
        pMain->mPostInitDone = true;
        MWBase::Environment::get().getMechanicsManager()->toggleAI();
        RecordStore::createPlaceholderInteriorCell();
        // Stop vanilla chargen scripts before they run - TES3MP handles chargen itself
        MWBase::Environment::get().getScriptManager()->getGlobalScripts().removeScript(
            ESM::RefId::stringRefId("CharGen"));
        // Process the first network update immediately after setup so that
        // ID_PLAYER_CELL_CHANGE packets find the placeholder cell already created.
        get().getNetworking()->update();
        PlayerRegistry::update(dt);
        get().getCellController()->updateDedicated(dt);
        get().updateWorld(dt);
        get().getGuiController()->update(dt);
        return;
    }
    /* End of tes3mp addition */

    get().getNetworking()->update();

    PlayerRegistry::update(dt);
    get().getCellController()->updateDedicated(dt);
    get().updateWorld(dt);

    get().getGuiController()->update(dt);
    get().getNetworking()->updateClientOnlyModsRefusal();
    WorldSync::updateScriptedTransforms(dt);
    SkillGain::update();
    RestSync::update();
    MapSync::update();
    LuaHooks::update(); // objects made by Lua without an echo

    ClientExtension::update(dt); // tes3mp addition (coop 0.52): optional client extension, no-op by default
}

void Main::flushFrameSends()
{
    if (pMain == nullptr || !pMain->mPostInitDone
        || MWBase::Environment::get().getStateManager()->getState() != MWBase::StateManager::State_Running)
        return;
    // Formerly a cast (or an attack press) set by the mechanics waited for the next frame's LocalPlayer::update
    get().getLocalPlayer()->updateAttackOrCast();
    get().getLocalPlayer()->flushStatsDynamic();
}

void Main::updateWorld(float dt) const
{

    if (!mLocalPlayer->processCharGen())
        return;

    if (!pMain->mWorldInitDone)
    {
        pMain->mWorldInitDone = true;
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Sending ID_PLAYER_BASEINFO to server");

        mNetworking->getPlayerPacket(ID_PLAYER_BASEINFO)->setPlayer(getLocalPlayer());
        mNetworking->getPlayerPacket(ID_LOADED)->setPlayer(getLocalPlayer());
        mNetworking->getPlayerPacket(ID_PLAYER_BASEINFO)->Send();
        mNetworking->getPlayerPacket(ID_LOADED)->Send();
        mLocalPlayer->primeStatsCache(); // no stats sent from the default values
        mLocalPlayer->updateStatsDynamic(true);
        get().getGuiController()->setChatVisible(true);
    }
    else
    {
        mLocalPlayer->update();
        mCellController->updateLocal(false);
    }
}

const Main &Main::get()
{
    return *pMain;
}

Networking *Main::getNetworking() const
{
    return mNetworking;
}

LocalSystem *Main::getLocalSystem() const
{
    return mLocalSystem;
}

LocalPlayer *Main::getLocalPlayer() const
{
    return mLocalPlayer;
}

GuiController *Main::getGuiController() const
{
    return mGuiController;
}

CellController *Main::getCellController() const
{
    return mCellController;
}

bool Main::isValidPacketScript(std::string scriptId)
{
    mwmp::BaseWorldstate *worldstate = get().getNetworking()->getWorldstate();

    if (Utils::vectorContains(worldstate->synchronizedClientScriptIds, scriptId))
        return true;

    return false;
}

bool Main::isValidPacketGlobal(std::string globalId)
{
    mwmp::BaseWorldstate *worldstate = get().getNetworking()->getWorldstate();

    if (Utils::vectorContains(worldstate->synchronizedClientGlobalIds, globalId))
        return true;

    return false;
}
