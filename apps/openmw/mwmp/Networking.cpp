#include <algorithm>
#include <stdexcept>
#include <iostream>
#include <map>
#include <string>

#include <components/openmw-mp/GameLanguage.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/Utils.hpp>
#include <components/openmw-mp/Version.hpp>
#include <components/openmw-mp/VersionCheck.hpp>
#include <components/openmw-mp/Packets/PacketPreInit.hpp>

#include <components/esm/luascripts.hpp>
#include <components/esm3/cellid.hpp>
#include <components/lua/configuration.hpp>
#include <components/files/configurationmanager.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwbase/windowmanager.hpp"
#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/lower.hpp>

#include "../mwclass/npc.hpp"

#include "../mwmechanics/combat.hpp"
#include "../mwmechanics/npcstats.hpp"

#include "../mwstate/statemanagerimp.hpp"

#include "../mwworld/cellstore.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/inventorystore.hpp"

#include <boost/crc.hpp>
#include <fstream>
#include <iterator>
#include <SDL_messagebox.h>
#include <RakSleep.h>
#include <chrono>
#include <iomanip>
#include <cstdlib>
#include <MessageIdentifiers.h>
#include <components/version/version.hpp>

#include "Networking.hpp"
#include "GUI/Localization.hpp"
#include "Main.hpp"
#include "MasterQuery.hpp"
#include "ServerPasswords.hpp"
#include "GameSettingsSync.hpp"
#include "GuiController.hpp"
#include "LuaHooks.hpp"
#include "processors/ProcessorInitializer.hpp"
#include "processors/SystemProcessor.hpp"
#include "processors/PlayerProcessor.hpp"
#include "processors/ObjectProcessor.hpp"
#include "processors/ActorProcessor.hpp"
#include "processors/WorldstateProcessor.hpp"
#include "CellController.hpp"
#include "GUI/MainMenuButtons.hpp"

using namespace mwmp;


// CRC32 of a Lua content file (.omwscripts) and of the scripts it declares, found in the data folders (the last one
// wins, as in OpenMW's virtual file system): an update of the Lua code changes it, not only of the list. The paths
// of the scripts it declares (VFS, lower case) are added to scripts
uint32_t mwmp::luaFileChecksum(const std::filesystem::path &file, const Files::Collections &collections,
    std::vector<std::string> &scripts)
{
    boost::crc_32_type crc;
    std::ifstream stream(file, std::ios::binary);
    const std::string content((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    crc.process_bytes(content.data(), content.size());
    ESM::LuaScriptsCfg cfg;
    try
    {
        LuaUtil::parseOMWScripts(cfg, content);
    }
    catch (const std::exception &e)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Lua file %s not read: %s", file.string().c_str(), e.what());
    }
    const Files::PathContainer &folders = collections.getPaths();
    for (const ESM::LuaScriptCfg &script : cfg.mScripts)
    {
        scripts.push_back(Misc::StringUtils::lowerCase(script.mScriptPath.value()));
        for (auto folder = folders.rbegin(); folder != folders.rend(); ++folder)
        {
            const std::filesystem::path path = *folder / std::string(script.mScriptPath.value());
            if (!std::filesystem::exists(path))
                continue;
            std::ifstream scriptStream(path, std::ios::binary);
            const std::string text((std::istreambuf_iterator<char>(scriptStream)), std::istreambuf_iterator<char>());
            crc.process_bytes(text.data(), text.size());
            break;
        }
    }
    return crc.checksum();
}

// The refusal in English, for the logs and the error codes
static std::string describeDataFilesRefusal(const DataFilesRefusal &refusal)
{
    if (refusal.isLanguage())
        return std::string(Networking::GAME_LANGUAGE_REFUSAL) + ": the server uses Morrowind in "
            + DataFilesCheck::languageName(refusal.serverLanguage) + ", yours is in "
            + DataFilesCheck::languageName(refusal.clientLanguage) + ".";
    std::string text = std::string(Networking::DATA_FILES_REFUSAL) + ":";
    for (const DataFileProblem &problem : refusal.problems)
    {
        switch (problem.kind)
        {
            case DataFileProblem::Kind::Missing:
                text += "\n" + problem.file + ": missing";
                break;
            case DataFileProblem::Kind::Extra:
                text += "\n" + problem.file + ": not used by the server";
                break;
            case DataFileProblem::Kind::Different:
                text += "\n" + problem.file + ": different version";
                break;
            case DataFileProblem::Kind::Order:
                text += "\nsame files, loaded in another order";
                break;
        }
    }
    return text;
}

std::string listComparison(PacketPreInit::PluginContainer checksums, PacketPreInit::PluginContainer checksumsResponse,
                      bool full = false)
{
    std::ostringstream sstr;
    size_t pluginNameLen1 = 0;
    size_t pluginNameLen2 = 0;
    for (const auto &checksum : checksums)
        if (pluginNameLen1 < checksum.first.size())
            pluginNameLen1 = checksum.first.size();

    for (const auto &checksum : checksums)
        if (pluginNameLen2 < checksum.first.size())
            pluginNameLen2 = checksum.first.size();

    Utils::printWithWidth(sstr, "Your current plugins are:", pluginNameLen1 + 16);
    sstr << "To join this server, use:\n";

    Utils::printWithWidth(sstr, "name", pluginNameLen1 + 2);
    Utils::printWithWidth(sstr, "hash", 14);
    Utils::printWithWidth(sstr, "name", pluginNameLen2 + 2);
    sstr << "hash\n";

    for (size_t i = 0; i < checksums.size() || i < checksumsResponse.size(); i++)
    {
        std::string plugin;
        unsigned val;

        if (i < checksums.size())
        {
            plugin = checksums.at(i).first;
            val = checksums.at(i).second[0];

            Utils::printWithWidth(sstr, plugin, pluginNameLen1 + 2);
            Utils::printWithWidth(sstr, Utils::intToHexStr(val), 14);
        }
        else
            Utils::printWithWidth(sstr, "", pluginNameLen1 + 16);

        if (i < checksumsResponse.size())
        {
            Utils::printWithWidth(sstr, checksumsResponse[i].first, pluginNameLen2 + 2);
            if (checksumsResponse[i].second.size() > 0)
            {
                if (full)
                    for (size_t j = 0; j < checksumsResponse[i].second.size(); j++)
                        Utils::printWithWidth(sstr, Utils::intToHexStr(checksumsResponse[i].second[j]), 14);
                else
                    sstr << Utils::intToHexStr(checksumsResponse[i].second[0]);
            }
            else
                sstr << "any";
        }

        sstr << "\n";
    }

    return sstr.str();
}

Networking::Networking(): peer(RakNet::RakPeerInterface::GetInstance()), systemPacketController(peer),
    playerPacketController(peer), actorPacketController(peer), objectPacketController(peer),
    worldstatePacketController(peer)
{
    RakNet::SocketDescriptor sd;
    sd.port=0;
    auto b = peer->Startup(1, &sd, 1);
    RakAssert(b==RakNet::CRABNET_STARTED);

    systemPacketController.SetStream(0, &bsOut);
    playerPacketController.SetStream(0, &bsOut);
    actorPacketController.SetStream(0, &bsOut);
    objectPacketController.SetStream(0, &bsOut);
    worldstatePacketController.SetStream(0, &bsOut);

    connected = 0;
    ProcessorInitializer();

    /*
        Latency: packets of an action the player waits for (spell, active effect, health shown to the allies, item taken or dropped,
        door, activation, container) wake CrabNet's update thread at once instead of waiting up to its 10 ms tick
        (15.6 ms under Windows). Client side only, protocol unchanged; CrabNet keeps the send order (one FIFO of
        buffered commands), IMMEDIATE_PRIORITY only wakes the thread.
    */
    for (RakNet::MessageID id : { ID_PLAYER_CAST, ID_PLAYER_SPELLS_ACTIVE, ID_PLAYER_STATS_DYNAMIC })
        playerPacketController.GetPacket(id)->setPriority(IMMEDIATE_PRIORITY);
    for (RakNet::MessageID id : { ID_ACTOR_CAST, ID_ACTOR_SPELLS_ACTIVE })
        actorPacketController.GetPacket(id)->setPriority(IMMEDIATE_PRIORITY);
    for (RakNet::MessageID id : { ID_OBJECT_ACTIVATE, ID_OBJECT_PLACE, ID_OBJECT_SPAWN, ID_OBJECT_DELETE,
             ID_OBJECT_LOCK, ID_OBJECT_TRAP, ID_DOOR_STATE, ID_CONTAINER })
        objectPacketController.GetPacket(id)->setPriority(IMMEDIATE_PRIORITY);
}

Networking::~Networking()
{
    peer->Shutdown(100);
    peer->CloseConnection(peer->GetSystemAddressFromIndex(0), true, 0);
    RakNet::RakPeerInterface::DestroyInstance(peer);
}

void Networking::update()
{
    RakNet::Packet *packet;
    std::string errmsg = "";

    // Replay one buffered packet per update() call (after postInitDone) so the GUI
    // has a full frame to react between packets (e.g. password box before baseinfo).
    if (!pendingPackets.empty() && mwmp::Main::isPostInitDone())
    {
        std::vector<unsigned char> data = std::move(pendingPackets.front());
        pendingPackets.erase(pendingPackets.begin());
        receiveMessage(data);
    }

    if (pendingPackets.empty())
    {
        std::vector<std::vector<unsigned char>> held;
        held.swap(heldPackets);
        for (std::vector<unsigned char>& data : held)
            receiveMessage(data);
    }

    for (packet=peer->Receive(); packet; peer->DeallocatePacket(packet), packet=peer->Receive())
    {
        switch (packet->data[0])
        {
            case ID_REMOTE_DISCONNECTION_NOTIFICATION:
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Another client has disconnected.");
                break;
            case ID_REMOTE_CONNECTION_LOST:
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Another client has lost connection.");
                break;
            case ID_REMOTE_NEW_INCOMING_CONNECTION:
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Another client has connected.");
                break;
            case ID_CONNECTION_REQUEST_ACCEPTED:
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Our connection request has been accepted.");
                break;
            case ID_NEW_INCOMING_CONNECTION:
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "A connection is incoming.");
                break;
            case ID_NO_FREE_INCOMING_CONNECTIONS:
                errmsg = "The server is full.";
                break;
            case VersionCheck::ID_MWNET_REFUSED: // why the server closes our connection
            {
                std::string reason;
                if (!VersionCheck::readRefusal(*packet, reason))
                    reason = SERVER_REFUSED;
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "%s", reason.c_str());
                if (lastError.empty()) // the first one: a ban, then the kick that follows it
                    lastError = reason;
                break;
            }
            case ID_DISCONNECTION_NOTIFICATION:
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Disconnected from server.");
                if (connected && lastError.empty())
                    lastError = SERVER_CLOSED;
                connected = false;
                GameSettingsSync::restorePlayerGameSettings();
                Main::get().getGuiController()->requestShowBrowser();
                return;
            case ID_CONNECTION_LOST:
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Connection to server lost.");
                if (connected && lastError.empty())
                    lastError = SERVER_LOST;
                connected = false;
                GameSettingsSync::restorePlayerGameSettings();
                Main::get().getGuiController()->requestShowBrowser();
                return;
            default:
                // Not before the older packets still to be replayed
                if (!pendingPackets.empty())
                    heldPackets.emplace_back(packet->data, packet->data + packet->length);
                else
                    receiveMessage(packet);
                break;
        }
    }

    if (!errmsg.empty())
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, errmsg.c_str());
        lastError = errmsg;
        connected = false;
        GameSettingsSync::restorePlayerGameSettings();
        Main::get().getGuiController()->requestShowBrowser();
    }
}

void Networking::connect(const std::string &ip, unsigned short port, std::vector<std::string> &content, Files::Collections &collections)
{
    // At start (--connect): the steps one after the other, the game waits for the end
    startConnect(ip, port, content, collections);
    while (isConnecting())
    {
        RakSleep(10);
        stepConnect();
    }
}

bool Networking::startAttempt()
{
    const RakNet::ConnectionAttemptResult result = peer->Connect(connectTarget.ToString(false), connectTarget.GetPort(),
        connectPassword.c_str(), (int) connectPassword.size(), 0, 0, 3, 500, 0);
    // a retry while the previous attempt is still running keeps waiting for its answer
    return result == RakNet::CONNECTION_ATTEMPT_STARTED || result == RakNet::CONNECTION_ATTEMPT_ALREADY_IN_PROGRESS
        || result == RakNet::ALREADY_CONNECTED_TO_ENDPOINT;
}

void Networking::startConnect(const std::string &ip, unsigned short port, std::vector<std::string> &content, Files::Collections &collections,
    const std::string &resolvedIp)
{
    cancelConnect(); // one connection at a time
    lastError.clear(); // the reason shown is the one of this attempt
    joinedAddress = ip + ":" + std::to_string(port);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Connecting to %s%s%s", joinedAddress.c_str(), resolvedIp.empty() ? "" : " at ",
        resolvedIp.c_str());
    // Settings enforced by a previous server do not follow the player to this one
    GameSettingsSync::restorePlayerGameSettings();

    connectTarget = RakNet::SystemAddress();
    connectTarget.SetBinaryAddress(resolvedIp.empty() ? ip.c_str() : resolvedIp.c_str());
    connectTarget.SetPortHostOrder(port);
    connectContent = &content;
    connectCollections = &collections;

    // Fixed password of our protocol (Version.hpp); versions are compared by ID_MWNET_VERSION
    connectPassword = TES3MP_CONNECTION_PASSWORD;
    // A server may use another one, as a server that is not ours would (TES3MP 0.8.1: wrong password message)
    const char *testPassword = std::getenv("TES3MP_TEST_CONNECTION_PASSWORD");
    if (testPassword != nullptr && *testPassword != 0)
        connectPassword = testPassword;

    // Packets left from the previous connection (its own end, after a disconnection from this side) belong to
    // it, not to this attempt
    for (RakNet::Packet *packet = peer->Receive(); packet; peer->DeallocatePacket(packet), packet = peer->Receive())
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Packet %i of the previous connection dropped", packet->data[0]);

    signInState = SignInState::None;
    connectStep = ConnectStep::Connecting;
    connectStart = std::chrono::steady_clock::now();
    retryAt = {};
    if (!startAttempt())
        endConnect("Connection attempt failed.");
}

void Networking::stepConnect()
{
    switch (connectStep)
    {
        case ConnectStep::Connecting:
            stepConnecting();
            break;
        case ConnectStep::PreInit:
            stepPreInit();
            break;
        case ConnectStep::SignIn:
            stepSignIn();
            break;
        case ConnectStep::Idle:
            break;
    }
}

void Networking::cancelConnect()
{
    if (!isConnecting())
        return;
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Connection to %s cancelled", joinedAddress.c_str());
    if (connectStep == ConnectStep::Connecting)
    {
        // an answer may already be on its way: the connection it would open is closed too
        peer->CancelConnectionAttempt(connectTarget);
        peer->CloseConnection(connectTarget, true, 0);
    }
    connectStep = ConnectStep::Idle;
    signInState = SignInState::None;
    disconnect();
    lastError.clear();
}

void Networking::endConnect(const std::string &error)
{
    connectStep = ConnectStep::Idle;
    if (error.empty())
        return;
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "%s", error.c_str());
    lastError = error;
}

void Networking::stepConnecting()
{
    // Every answer ends the wait (before, an unexpected one, such as ID_ALREADY_CONNECTED, left the
    // client waiting forever). ID_ALREADY_CONNECTED: the server still holds our previous connection (kick or drop
    // not acknowledged yet, up to 10 s): try again until it is closed
    constexpr auto AlreadyConnectedRetry = std::chrono::seconds(15);
    constexpr auto Deadline = std::chrono::seconds(30);
    const auto now = std::chrono::steady_clock::now();
    if (now - connectStart > Deadline)
    {
        peer->CancelConnectionAttempt(connectTarget);
        return endConnect(NO_ANSWER);
    }
    if (retryAt != std::chrono::steady_clock::time_point())
    {
        if (now < retryAt)
            return;
        retryAt = {};
        if (!startAttempt())
            return endConnect("Connection attempt failed.");
    }

    std::string errmsg;
    bool accepted = false;
    RakNet::Packet *packet = nullptr;
    while (errmsg.empty() && !accepted && retryAt == std::chrono::steady_clock::time_point()
        && (packet = peer->Receive()) != nullptr)
    {
        switch (packet->data[0])
        {
            case ID_ALREADY_CONNECTED:
            case ID_CONNECTION_LOST:
            {
                // The server answered: our previous connection, not closed there yet, refuses the new one
                if (now - connectStart < AlreadyConnectedRetry)
                {
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN,
                        "The server still holds our previous connection (identifier %i): retrying",
                        packet->data[0]);
                    retryAt = now + std::chrono::milliseconds(500);
                }
                else
                    errmsg = packet->data[0] == ID_CONNECTION_LOST ? "Connection lost during connection attempt." : "The server still holds the previous connection of this client. Try again.";
                break;
            }
            case ID_IP_RECENTLY_CONNECTED:
                errmsg = "Connection refused: this address connected too recently. Try again in a few seconds.";
                break;
            case ID_NO_FREE_INCOMING_CONNECTIONS:
                errmsg = "The server is full.";
                break;
            case ID_CONNECTION_ATTEMPT_FAILED:
                errmsg = "Connection failed. The server may be offline or a firewall is blocking the connection.";
                break;
            case ID_INVALID_PASSWORD:
                // The RakNet password is the same for all our versions: this is not one of our servers
                errmsg = NOT_COOP_SERVER_REFUSAL + VersionCheck::describe(VersionCheck::own()) + ".";
                break;
            case ID_INCOMPATIBLE_PROTOCOL_VERSION:
                errmsg = "Network protocol mismatch! Make sure your client is on the same version as the server.";
                break;
            case ID_CONNECTION_REQUEST_ACCEPTED:
            {
                serverAddr = packet->systemAddress;
                BaseClientPacketProcessor::SetServerAddr(packet->systemAddress);
                connected = true;
                accepted = true;
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Received ID_CONNECTION_REQUESTED_ACCEPTED from %s",
                                   serverAddr.ToString());
                // Our version first; the server answers only a mismatch (read during preInit)
                RakNet::BitStream versionStream;
                VersionCheck::write(versionStream, VersionCheck::own());
                peer->Send(&versionStream, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, serverAddr, false);
                break;
            }
            case ID_DISCONNECTION_NOTIFICATION:
                errmsg = DISCONNECTED_WHILE_CONNECTING;
                break;
            case ID_CONNECTION_BANNED:
                errmsg = "You have been banned from this server.";
                break;
            default:
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Connection message with identifier %i has arrived in initialization.",
                                   packet->data[0]);
        }
        peer->DeallocatePacket(packet);
    }

    if (!errmsg.empty())
        endConnect(errmsg);
    else if (accepted)
    {
        connectStep = ConnectStep::PreInit;
        sendPreInit(*connectContent, *connectCollections);
    }
}

bool Networking::startRetrySignIn()
{
    if (!connected || signInState != SignInState::Retry || isConnecting())
        return false;
    lastError.clear();
    sendSignInProof();
    startSignIn();
    return true;
}

void Networking::sendSignInProof()
{
    LocalSystem *system = getLocalSystem();
    BaseSystem answer(system->guid);
    answer.signIn.status = BaseSystem::SignIn::Proof;
    answer.signIn.proof = system->signInProof(signInSalt, signInNonce);
    SystemPacket *packet = systemPacketController.GetPacket(ID_SYSTEM_SIGN_IN);
    packet->setSystem(&answer);
    packet->Send(serverAddr);
    packet->setSystem(system);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Sign-in proof sent");
}

void Networking::startSignIn()
{
    signInState = SignInState::None;
    stepDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    connectStep = ConnectStep::SignIn;
}

void Networking::stepSignIn()
{
    // The server asks for the handshake (name and intent), then sends the account salt and a nonce; the answer
    // is a proof, never the password. Other packets are kept for the replay once the world exists
    LocalSystem *system = getLocalSystem();
    if (!connected)
        return endConnect("");
    if (std::chrono::steady_clock::now() > stepDeadline)
    {
        signInState = SignInState::Failed;
        disconnect();
        return endConnect(NO_SIGN_IN_ANSWER);
    }
    for (RakNet::Packet *packet = peer->Receive(); packet; packet = peer->Receive())
    {
        const unsigned char id = packet->data[0];
        if (id == ID_DISCONNECTION_NOTIFICATION || id == ID_CONNECTION_LOST)
        {
            if (lastError.empty())
                lastError = DISCONNECTED_WHILE_CONNECTING;
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Server closed connection during sign-in.");
            connected = false;
            signInState = SignInState::Failed;
            peer->DeallocatePacket(packet);
            return endConnect("");
        }
        else if (id == VersionCheck::ID_MWNET_REFUSED)
        {
            std::string reason;
            lastError = VersionCheck::readRefusal(*packet, reason) ? reason : SERVER_REFUSED;
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Sign-in refused: %s", lastError.c_str());
            signInState = SignInState::Failed;
            peer->DeallocatePacket(packet);
            disconnect();
            return endConnect("");
        }
        else if (id == ID_SYSTEM_HANDSHAKE)
        {
            SystemPacket *handshake = systemPacketController.GetPacket(ID_SYSTEM_HANDSHAKE);
            handshake->setSystem(system);
            handshake->Send(serverAddr);
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Handshake sent with intent %i", (int) system->connectIntent);
        }
        else if (id == ID_SYSTEM_SIGN_IN)
        {
            RakNet::BitStream bsIn(&packet->data[1], packet->length, false);
            RakNet::RakNetGUID guid;
            bsIn.Read(guid);
            BaseSystem received;
            SystemPacket *signIn = systemPacketController.GetPacket(ID_SYSTEM_SIGN_IN);
            signIn->SetReadStream(&bsIn);
            signIn->setSystem(&received);
            signIn->Read();
            signIn->setSystem(system);
            if (!signIn->isPacketValid())
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Malformed sign-in packet ignored");
            else if (received.signIn.status == BaseSystem::SignIn::Accepted)
            {
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Sign-in accepted");
                signInState = SignInState::Accepted;
                lastError.clear(); // of a password asked again
                // the main menu's Continue
                mwmp::gui::MainMenuButtons::rememberCharacter(
                    serverAddr.ToString(true, ':'), Main::get().getLocalSystem()->playerName, joinedAddress);
                ServerPasswords::accepted(serverAddr.ToString(true, ':'));
                system->setSignInPassword(""); // the hash is not kept once signed in
                peer->DeallocatePacket(packet);
                bufferPostPreInitPackets();
                return endConnect("");
            }
            else if (received.signIn.status == BaseSystem::SignIn::Challenge)
            {
                signInSalt = received.signIn.salt;
                signInNonce = received.signIn.nonce;
                if (!received.signIn.message.empty())
                {
                    // Asked again (wrong password): the connection stays open for the next try
                    lastError = received.signIn.message;
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Sign-in asked again: %s", lastError.c_str());
                    signInState = SignInState::Retry;
                    peer->DeallocatePacket(packet);
                    return endConnect("");
                }
                sendSignInProof();
            }
        }
        else if (id >= ID_USER_PACKET_ENUM)
            pendingPackets.push_back(std::vector<unsigned char>(packet->data, packet->data + packet->length));
        peer->DeallocatePacket(packet);
    }
}

bool Networking::retrySignIn()
{
    // The blocking form (test client): the steps one after the other
    if (!startRetrySignIn())
        return false;
    while (isConnecting())
    {
        RakSleep(10);
        stepConnect();
    }
    return connected && signInState == SignInState::Accepted;
}

void Networking::bufferPostPreInitPackets()
{
    // Buffer packets the server sends immediately after preInit
    // (ID_PLAYER_BASEINFO, ID_PLAYER_CELL_CHANGE etc.) so they can be
    // replayed via receiveMessage() on the first update() call once the
    // game world exists. newGame() blocks ~300ms so we wait long enough
    // for the server's initial burst to arrive.
    RakSleep(50);
    for (RakNet::Packet *p = peer->Receive(); p; peer->DeallocatePacket(p), p = peer->Receive())
    {
        if (p->data[0] == ID_DISCONNECTION_NOTIFICATION || p->data[0] == ID_CONNECTION_LOST)
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Server closed connection after preInit.");
            connected = false;
            peer->DeallocatePacket(p);
            return;
        }
        // Buffer all packets; they are replayed one-per-frame in update()
        // so the GUI has time to react between each packet (e.g. password box
        // must be shown and answered before ID_PLAYER_BASEINFO fires).
        pendingPackets.push_back(std::vector<unsigned char>(p->data, p->data + p->length));
    }
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Buffered %d post-preInit packet(s) for replay.", (int)pendingPackets.size());
}

void Networking::sendPreInit(std::vector<std::string> &content, Files::Collections &collections)
{
    PacketPreInit::PluginContainer &checksums = preInitChecksums;
    std::vector<LoadedFile> &luaFiles = preInitLuaFiles;
    std::vector<std::pair<std::string, std::vector<std::string>>> &luaFileScripts = preInitLuaScripts;
    checksums.clear();
    luaFiles.clear();
    luaFileScripts.clear();
    requiredMods.clear();
    requiredModProblems.clear();
    dataFilesRefusal = DataFilesRefusal();
    clientOnlyMods.clear();
    clientOnlyModsPolicyApplied = false;
    clientOnlyModsRefusalShown = false;
    std::vector<std::string>::const_iterator it(content.begin());
    for (int idx = 0; it != content.end(); ++it, ++idx)
    {
        boost::filesystem::path filename(*it);
        std::string ext = filename.extension().string();
        // MultiDirCollection expects extension WITHOUT leading dot
        if (!ext.empty() && ext[0] == '.')
            ext = ext.substr(1);

        // An .omwscripts file is a purely client-side Lua mod, outside the list of data files checked by the server
        // (see applyClientOnlyModsPolicy); sent apart with its CRC32, for the required mods of the server
        if (Misc::StringUtils::ciEqual(ext, "omwscripts"))
        {
            clientOnlyMods.push_back(*it);
            const Files::MultiDirCollection& luaCollection = collections.getCollection(ext);
            luaFileScripts.emplace_back(*it, std::vector<std::string>());
            const uint32_t crc = luaCollection.doesExist(*it)
                ? luaFileChecksum(luaCollection.getPath(*it), collections, luaFileScripts.back().second)
                : 0;
            luaFiles.emplace_back(*it, crc);
            LOG_APPEND(TimedLog::LOG_WARN, "client-only mod: %s (Lua file crc: %X)\n", it->c_str(), crc);
            continue;
        }
        const Files::MultiDirCollection& col = collections.getCollection(ext);
        if (col.doesExist(*it))
        {
            PacketPreInit::HashList hashList;
            unsigned crc32 = Utils::crc32Checksum(col.getPath(*it).string());
            hashList.push_back(crc32);
            checksums.push_back(make_pair(*it, hashList));

            LOG_APPEND(TimedLog::LOG_WARN, "idx: %d\tchecksum: %X\tfile: %s\n", idx, crc32, col.getPath(*it).string().c_str());
        }
        else
        {
            std::string errmsg = "Plugin not found: \"" + *it + "\" (extension: \"" + filename.extension().string() + "\")";
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "%s", errmsg.c_str());
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, COOPMW_NAME " - Plugin not found", errmsg.c_str(), 0);
            throw std::runtime_error(errmsg);
        }
    }

    PacketPreInit packetPreInit(peer);
    RakNet::BitStream bs;
    RakNet::RakNetGUID guid;
    packetPreInit.setChecksums(&checksums);
    packetPreInit.setLuaFiles(&luaFiles);
    packetPreInit.setGUID(guid);
    packetPreInit.SetSendStream(&bs);
    packetPreInit.Send(serverAddr);
    // A server that accepts the connection and never answers it no longer keeps the player waiting
    stepDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
}

void Networking::stepPreInit()
{
    if (std::chrono::steady_clock::now() > stepDeadline)
    {
        disconnect();
        return endConnect(NO_ANSWER);
    }
    for (RakNet::Packet *packet = peer->Receive(); packet; packet = peer->Receive())
    {
        RakNet::BitStream bsIn(&packet->data[0], packet->length, false);
        unsigned char packetId;
        bsIn.Read(packetId);
        PacketPreInit::PluginContainer checksumsResponse;
        bool done = false;
        switch(packetId)
        {
            case ID_DISCONNECTION_NOTIFICATION:
            case ID_CONNECTION_LOST:
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Server closed connection during preInit.");
                connected = false;
                done = true;
                break;
            case VersionCheck::ID_MWNET_VERSION: // the server refused our version
            {
                VersionCheck::Info server;
                const VersionCheck::Info client = VersionCheck::own();
                lastError = VersionCheck::read(*packet, server)
                    ? VERSION_REFUSAL + VersionCheck::describe(server) + VERSION_REFUSAL_CLIENT
                        + VersionCheck::describe(client) + VERSION_REFUSAL_END
                    : VERSION_UNKNOWN_REFUSAL + VersionCheck::describe(client) + ").";
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "%s", lastError.c_str());
                connected = false;
                done = true;
                break;
            }
            case ID_GAME_PREINIT:
            {
                PacketPreInit packetPreInit(peer);
                bsIn.IgnoreBytes((unsigned) RakNet::RakNetGUID::size());
                packetPreInit.setChecksums(&checksumsResponse);
                packetPreInit.setRequiredMods(&requiredMods);
                packetPreInit.Packet(&bsIn, false);
                done = true;
                break;
            }
        }
        peer->DeallocatePacket(packet);
        if (done)
            return endPreInit(checksumsResponse);
    }
}

void Networking::endPreInit(const PacketPreInit::PluginContainer &checksumsResponse)
{
    getLocalPlayer()->guid = getLocalSystem()->guid = peer->GetMyGUID();
    pendingPackets.clear();
    heldPackets.clear();
    if (checkPreInitAnswer(checksumsResponse))
        startSignIn();
    else
        endConnect("");
}

bool Networking::checkPreInitAnswer(const PacketPreInit::PluginContainer &checksumsResponse)
{
    const PacketPreInit::PluginContainer &checksums = preInitChecksums;
    const std::vector<LoadedFile> &luaFiles = preInitLuaFiles;
    const auto &luaFileScripts = preInitLuaScripts;
    if (!checksumsResponse.empty()) // something wrong
    {
        dataFilesRefusal.problems = DataFilesCheck::compare(checksums, checksumsResponse);
        dataFilesRefusal.lines = compareDataFiles(checksums, checksumsResponse, requiredMods, luaFiles);
        dataFilesRefusal.serverFiles = checksumsResponse;
        findLanguageMismatch(checksumsResponse, *connectCollections);
        std::string errmsg = describeDataFilesRefusal(dataFilesRefusal);
        std::string comparison = listComparison(checksums, checksumsResponse, true);

        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "%s", errmsg.c_str());
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "%s", comparison.c_str());
        lastError = errmsg;
        connected = false;
        return false;
    }

    // Same check as the server's, to show the player what is missing (the server closes the connection)
    std::vector<LoadedFile> loadedFiles;
    for (const auto &file : checksums)
        loadedFiles.emplace_back(file.first, file.second.empty() ? 0u : file.second[0]);
    loadedFiles.insert(loadedFiles.end(), luaFiles.begin(), luaFiles.end());
    requiredModProblems = checkRequiredMods(requiredMods, loadedFiles);
    // A Lua write is traced back to the content file of its script (the last file declaring a script wins)
    std::map<std::string, LuaHooks::LuaModScript> modScripts;
    for (const auto &[file, scripts] : luaFileScripts)
        for (const std::string &script : scripts)
            modScripts[script] = LuaHooks::LuaModScript{ file, isRequiredModFile(requiredMods, file) };
    LuaHooks::setModScripts(std::move(modScripts));
    if (!requiredModProblems.empty())
    {
        lastError = std::string(REQUIRED_MODS_REFUSAL) + ":\n"
            + describeRequiredModProblems(requiredMods, requiredModProblems);
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "%s", lastError.c_str());
        connected = false;
    }
    else if (connected)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Required mods: %d, all loaded", (int)requiredMods.size());
        // a required Lua mod is no longer a client-only one ("allow client-only mods" does not refuse it)
        clientOnlyMods.erase(std::remove_if(clientOnlyMods.begin(), clientOnlyMods.end(),
                                 [this](const std::string &file) {
                                     if (!isRequiredModFile(requiredMods, file))
                                         return false;
                                     LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Required Lua mod, not client-only: %s",
                                         file.c_str());
                                     return true;
                                 }),
            clientOnlyMods.end());
    }
    return connected;
}

// Another language of Morrowind than the server's, only when both are certain: else the refusal names the files
void Networking::findLanguageMismatch(const PacketPreInit::PluginContainer &serverFiles, const Files::Collections &collections)
{
    const bool masterDiffers = std::any_of(dataFilesRefusal.problems.begin(), dataFilesRefusal.problems.end(),
        [](const DataFileProblem &problem) {
            return problem.kind == DataFileProblem::Kind::Different
                && Misc::StringUtils::ciEqual(problem.file, GameLanguage::MASTER_FILE);
        });
    if (!masterDiffers)
        return;

    const std::string clientLanguage
        = DataFilesCheck::languageOfFile(collections.getCollection("esm").getPath(GameLanguage::MASTER_FILE));
    std::string serverLanguage;
    for (const auto &file : serverFiles)
        if (Misc::StringUtils::ciEqual(file.first, GameLanguage::MASTER_FILE))
            serverLanguage = GameLanguage::ofChecksums(file.second);
    // not official files: the language the server declares, asked without a connection
    ServerDetails details;
    if (serverLanguage.empty() && !clientLanguage.empty()
        && MasterQuery::queryDetails(serverAddr.ToString(false), serverAddr.GetPort(), details))
    {
        for (const auto &rule : details.rules)
            if (rule.first == GameLanguage::RULE)
                serverLanguage = DataFilesCheck::knownLanguage(rule.second);
    }
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Game language: server %s, client %s",
        serverLanguage.empty() ? "unknown" : serverLanguage.c_str(),
        clientLanguage.empty() ? "unknown" : clientLanguage.c_str());
    if (serverLanguage.empty() || clientLanguage.empty() || serverLanguage == clientLanguage)
        return;
    dataFilesRefusal.serverLanguage = serverLanguage;
    dataFilesRefusal.clientLanguage = clientLanguage;
}

void Networking::receiveMessage(std::vector<unsigned char>& data)
{
    RakNet::Packet packet;
    packet.data = data.data();
    packet.length = static_cast<unsigned int>(data.size());
    packet.systemAddress = serverAddr;
    receiveMessage(&packet);
}

void Networking::receiveMessage(RakNet::Packet *packet)
{
    if (packet->length < 2)
        return;
    if (BasePacket::trace) // test client command "nettrace"
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[NET] recv id=%u", (unsigned)packet->data[0]);

    if (systemPacketController.ContainsPacket(packet->data[0]))
    {
        if (!SystemProcessor::Process(*packet))
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Unhandled SystemPacket with identifier %i has arrived", packet->data[0]);
    }
    else if (playerPacketController.ContainsPacket(packet->data[0]))
    {
        if (!PlayerProcessor::Process(*packet))
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Unhandled PlayerPacket with identifier %i has arrived", packet->data[0]);
    }
    else if (actorPacketController.ContainsPacket(packet->data[0]))
    {
        if (!ActorProcessor::Process(*packet, receivedActorList))
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Unhandled ActorPacket with identifier %i has arrived", packet->data[0]);
    }
    else if (objectPacketController.ContainsPacket(packet->data[0]))
    {
        if (!ObjectProcessor::Process(*packet, receivedObjectList))
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Unhandled ObjectPacket with identifier %i has arrived", packet->data[0]);
    }
    else if (worldstatePacketController.ContainsPacket(packet->data[0]))
    {
        if (!WorldstateProcessor::Process(*packet, worldstate))
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Unhandled WorldstatePacket with identifier %i has arrived", packet->data[0]);
    }
}

SystemPacket *Networking::getSystemPacket(RakNet::MessageID id)
{
    return systemPacketController.GetPacket(id);
}

PlayerPacket *Networking::getPlayerPacket(RakNet::MessageID id)
{
    return playerPacketController.GetPacket(id);
}

ActorPacket *Networking::getActorPacket(RakNet::MessageID id)
{
    return actorPacketController.GetPacket(id);
}

ObjectPacket *Networking::getObjectPacket(RakNet::MessageID id)
{
    return objectPacketController.GetPacket(id);
}

WorldstatePacket *Networking::getWorldstatePacket(RakNet::MessageID id)
{
    return worldstatePacketController.GetPacket(id);
}

LocalSystem *Networking::getLocalSystem()
{
    return mwmp::Main::get().getLocalSystem();
}

LocalPlayer *Networking::getLocalPlayer()
{
    return mwmp::Main::get().getLocalPlayer();
}

ActorList *Networking::getActorList()
{
    return &actorList;
}

ObjectList *Networking::getObjectList()
{
    return &objectList;
}

Worldstate *Networking::getWorldstate()
{
    return &worldstate;
}

bool Networking::isConnected()
{
    return connected && connectStep == ConnectStep::Idle;
}

void Networking::applyClientOnlyModsPolicy(bool allowed)
{
    // Called on every ID_GAME_SETTINGS: the server sends several at connection, not all with its
    // config.gameSettings. A packet without the setting counts as "allowed" without settling anything; the refusal
    // is shown once
    if (allowed || clientOnlyMods.empty())
    {
        if (!clientOnlyModsPolicyApplied)
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Client-only mods allowed by the server (%d in use)",
                (int)clientOnlyMods.size());
        clientOnlyModsPolicyApplied = true;
        return;
    }
    if (clientOnlyModsRefusalShown)
        return;
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Client-only mods refused by the server (%d in use)",
        (int)clientOnlyMods.size());

    std::string mods;
    for (const std::string& mod : clientOnlyMods)
        mods += "\n- " + mod;
    const std::string message = gui::tr("ClientOnlyModsMessage", { { "mods", mods } });

    MWBase::Environment::get().getWindowManager()->interactiveMessageBox(message, { gui::tr("ClientOnlyModsLeave") });
    clientOnlyModsRefusalShown = true;
}

void Networking::updateClientOnlyModsRefusal()
{
    if (!clientOnlyModsRefusalShown)
        return;
    if (MWBase::Environment::get().getWindowManager()->readPressedButton() == -1)
        return;

    clientOnlyModsRefusalShown = false;
    std::string mods;
    for (const std::string& mod : clientOnlyMods)
        mods += (mods.empty() ? "" : ", ") + mod;
    lastError = CLIENT_ONLY_MODS_REFUSAL + mods + ").";
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "%s", lastError.c_str());
    disconnect();
    Main::get().getGuiController()->requestShowBrowser();
}

void Networking::sendRawForTest(const std::string &bytes)
{
    // Test client command "badpacket": bytes sent as they are, to check that the server rejects a malformed packet
    if (connected && !bytes.empty())
        peer->Send(bytes.data(), (int) bytes.size(), HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, serverAddr, false);
}

void Networking::dropForTest()
{
    // Test client command "drop": the connection is closed without notifying the server, which keeps it until its
    // timeout (as a crash or a lost acknowledgement would), then back to the browser
    if (connected)
    {
        peer->CloseConnection(serverAddr, false, 0);
        connected = false;
    }
    GameSettingsSync::restorePlayerGameSettings();
    Main::get().getGuiController()->requestShowBrowser();
}

void Networking::disconnect()
{
    if (connected)
    {
        peer->CloseConnection(serverAddr, true, 0);
        connected = false;
    }
    GameSettingsSync::restorePlayerGameSettings();
}
