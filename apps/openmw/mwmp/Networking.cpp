#include <algorithm>
#include <stdexcept>
#include <iostream>
#include <map>
#include <string>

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
#include "Main.hpp"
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
static uint32_t luaFileChecksum(const std::filesystem::path &file, const Files::Collections &collections,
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

std::string listDiscrepancies(PacketPreInit::PluginContainer checksums, PacketPreInit::PluginContainer checksumsResponse)
{
    std::ostringstream sstr;
    sstr << "Your plugins or their load order don't match the server's. A full comparison is included in your debug window and latest log file. In short, the following discrepancies have been found:\n\n";

    int discrepancyCount = 0;

    for (size_t fileIndex = 0; fileIndex < checksums.size() || fileIndex < checksumsResponse.size(); fileIndex++)
    {
        if (fileIndex >= checksumsResponse.size())
        {
            discrepancyCount++;

            if (discrepancyCount > 1)
                sstr << "\n";

            std::string clientFilename = checksums.at(fileIndex).first;

            sstr << fileIndex << ": ";
            sstr << clientFilename << " is past the number of plugins used by the server";
        }
        else if (fileIndex >= checksums.size())
        {
            discrepancyCount++;

            if (discrepancyCount > 1)
                sstr << "\n";

            std::string serverFilename = checksumsResponse.at(fileIndex).first;

            sstr << fileIndex << ": ";
            sstr << serverFilename << " is completely missing from the client but required by the server";
        }
        else
        {
            std::string clientFilename = checksums.at(fileIndex).first;
            std::string serverFilename = checksumsResponse.at(fileIndex).first;

            std::string clientChecksum = Utils::intToHexStr(checksums.at(fileIndex).second.at(0));

            bool filenameMatches = false;
            bool checksumMatches = false;
            std::string eligibleChecksums = "";

            if (Misc::StringUtils::ciEqual(clientFilename, serverFilename))
                filenameMatches = true;

            if (checksumsResponse.at(fileIndex).second.size() > 0)
            {
                for (size_t checksumIndex = 0; checksumIndex < checksumsResponse.at(fileIndex).second.size(); checksumIndex++)
                {
                    std::string serverChecksum = Utils::intToHexStr(checksumsResponse.at(fileIndex).second.at(checksumIndex));

                    if (checksumIndex != 0)
                        eligibleChecksums = eligibleChecksums + " or ";

                    eligibleChecksums = eligibleChecksums + serverChecksum;

                    if (Misc::StringUtils::ciEqual(clientChecksum, serverChecksum))
                    {
                        checksumMatches = true;
                        break;
                    }
                }
            }
            else
                checksumMatches = true;

            if (!filenameMatches || !checksumMatches)
            {
                discrepancyCount++;

                if (discrepancyCount > 1)
                    sstr << "\n";

                sstr << fileIndex << ": ";

                if (!filenameMatches)
                    sstr << clientFilename << " doesn't match " << serverFilename;

                if (!filenameMatches && !checksumMatches)
                    sstr << ", ";

                if (!checksumMatches)
                    sstr << "checksum " << clientChecksum << " doesn't match " << eligibleChecksums;
            }
        }
    }

    return sstr.str();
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
        Latency: packets of an action the player waits for (spell, active effect, item taken or dropped,
        door, activation, container) wake CrabNet's update thread at once instead of waiting up to its 10 ms tick
        (15.6 ms under Windows). Client side only, protocol unchanged; CrabNet keeps the send order (one FIFO of
        buffered commands), IMMEDIATE_PRIORITY only wakes the thread.
    */
    for (RakNet::MessageID id : { ID_PLAYER_CAST, ID_PLAYER_SPELLS_ACTIVE })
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
        RakNet::Packet fake;
        fake.data = data.data();
        fake.length = (unsigned int)data.size();
        fake.systemAddress = serverAddr;
        receiveMessage(&fake);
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
                lastError = VersionCheck::readRefusal(*packet, reason) ? reason : "The server refused the connection.";
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "%s", lastError.c_str());
                break;
            }
            case ID_DISCONNECTION_NOTIFICATION:
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Disconnected from server.");
                connected = false;
                GameSettingsSync::restorePlayerGameSettings();
                Main::get().getGuiController()->requestShowBrowser();
                return;
            case ID_CONNECTION_LOST:
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Connection to server lost.");
                connected = false;
                GameSettingsSync::restorePlayerGameSettings();
                Main::get().getGuiController()->requestShowBrowser();
                return;
            default:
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
    lastError.clear(); // the reason shown is the one of this attempt
    // Settings enforced by a previous server do not follow the player to this one
    GameSettingsSync::restorePlayerGameSettings();

    RakNet::SystemAddress master;
    master.SetBinaryAddress(ip.c_str());
    master.SetPortHostOrder(port);
    std::string errmsg = "";

    // Fixed password of our protocol (Version.hpp); versions are compared by ID_MWNET_VERSION
    std::string password = TES3MP_CONNECTION_PASSWORD;
    // A server may use another one, as a server that is not ours would (TES3MP 0.8.1: wrong password message)
    const char *testPassword = std::getenv("TES3MP_TEST_CONNECTION_PASSWORD");
    if (testPassword != nullptr && *testPassword != 0)
        password = testPassword;

    auto startAttempt = [&]() {
        const RakNet::ConnectionAttemptResult result = peer->Connect(master.ToString(false), master.GetPort(),
            password.c_str(), (int) password.size(), 0, 0, 3, 500, 0);
        // a retry while the previous attempt is still running keeps waiting for its answer
        return result == RakNet::CONNECTION_ATTEMPT_STARTED || result == RakNet::CONNECTION_ATTEMPT_ALREADY_IN_PROGRESS
            || result == RakNet::ALREADY_CONNECTED_TO_ENDPOINT;
    };
    // Packets left from the previous connection (its own end, after a disconnection from this side) belong to
    // it, not to this attempt
    for (RakNet::Packet *packet = peer->Receive(); packet; peer->DeallocatePacket(packet), packet = peer->Receive())
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Packet %i of the previous connection dropped", packet->data[0]);

    bool queue = true;
    if (!startAttempt())
    {
        errmsg = "Connection attempt failed.\n";
        queue = false;
    }

    // Every answer ends the wait (before, an unexpected one, such as ID_ALREADY_CONNECTED, left the
    // client waiting forever). ID_ALREADY_CONNECTED: the server still holds our previous connection (kick or drop
    // not acknowledged yet, up to 10 s): try again until it is closed
    const auto start = std::chrono::steady_clock::now();
    constexpr auto AlreadyConnectedRetry = std::chrono::seconds(15);
    constexpr auto Deadline = std::chrono::seconds(30);
    while (queue)
    {
        if (std::chrono::steady_clock::now() - start > Deadline)
        {
            errmsg = "No answer from the server.";
            break;
        }
        RakSleep(10);
        for (RakNet::Packet *packet = peer->Receive(); queue && packet; peer->DeallocatePacket(packet), packet = peer->Receive())
        {
            switch (packet->data[0])
            {
                case ID_ALREADY_CONNECTED:
                case ID_CONNECTION_LOST:
                {
                    // The server answered: our previous connection, not closed there yet, refuses the new one
                    if (std::chrono::steady_clock::now() - start < AlreadyConnectedRetry)
                    {
                        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN,
                            "The server still holds our previous connection (identifier %i): retrying",
                            packet->data[0]);
                        RakSleep(500);
                        if (!startAttempt())
                        {
                            errmsg = "Connection attempt failed.";
                            queue = false;
                        }
                    }
                    else
                    {
                        errmsg = packet->data[0] == ID_CONNECTION_LOST ? "Connection lost during connection attempt." : "The server still holds the previous connection of this client. Try again.";
                        queue = false;
                    }
                    break;
                }
                case ID_IP_RECENTLY_CONNECTED:
                    errmsg = "Connection refused: this address connected too recently. Try again in a few seconds.";
                    queue = false;
                    break;
                case ID_NO_FREE_INCOMING_CONNECTIONS:
                    errmsg = "The server is full.";
                    queue = false;
                    break;
                case ID_CONNECTION_ATTEMPT_FAILED:
                {
                    errmsg = "Connection failed. The server may be offline or a firewall is blocking the connection.";
                    queue = false;
                    break;
                }
                case ID_INVALID_PASSWORD:
                {
                    // The RakNet password is the same for all our versions: this is not one of our servers
                    errmsg = "Connection refused: this server is not a MWNet-Coop server (TES3MP 0.8.1 or another build). "
                        "Your client runs " + VersionCheck::describe(VersionCheck::own()) + ".";
                    queue = false;
                    break;
                }
                case ID_INCOMPATIBLE_PROTOCOL_VERSION:
                {
                    errmsg = "Network protocol mismatch! Make sure your client is on the same version as the server.";
                    queue = false;
                    break;
                }
                case ID_CONNECTION_REQUEST_ACCEPTED:
                {
                    serverAddr = packet->systemAddress;
                    BaseClientPacketProcessor::SetServerAddr(packet->systemAddress);

                    connected = true;
                    queue = false;

                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Received ID_CONNECTION_REQUESTED_ACCEPTED from %s",
                                       serverAddr.ToString());

                    // Our version first; the server answers only a mismatch (read during preInit)
                    RakNet::BitStream versionStream;
                    VersionCheck::write(versionStream, VersionCheck::own());
                    peer->Send(&versionStream, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, serverAddr, false);

                    break;
                }
                case ID_DISCONNECTION_NOTIFICATION:
                    errmsg = "Disconnected during connection attempt.";
                    queue = false;
                    break;
                case ID_CONNECTION_BANNED:
                    errmsg = "You have been banned from this server.";
                    queue = false;
                    break;
                default:
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Connection message with identifier %i has arrived in initialization.",
                                       packet->data[0]);
            }
        }
    }

    if (!errmsg.empty())
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, errmsg.c_str());
        lastError = errmsg;
    }
    else
    {
        preInit(content, collections);
        getLocalPlayer()->guid = getLocalSystem()->guid = peer->GetMyGUID();
        pendingPackets.clear();
        signInState = SignInState::None;

        if (connected && !exchangeSignIn())
            return; // refused, closed, or the password is asked again on this connection

        if (connected)
            bufferPostPreInitPackets();
    }
}

bool Networking::retrySignIn()
{
    if (!connected || signInState != SignInState::Retry)
        return false;
    lastError.clear();
    sendSignInProof();
    if (!exchangeSignIn())
        return false;
    bufferPostPreInitPackets();
    return connected;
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

bool Networking::exchangeSignIn()
{
    // The server asks for the handshake (name and intent), then sends the account salt and a nonce; the answer
    // is a proof, never the password. Other packets are kept for the replay once the world exists
    LocalSystem *system = getLocalSystem();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    signInState = SignInState::None;
    while (connected)
    {
        if (std::chrono::steady_clock::now() > deadline)
        {
            lastError = "No answer from the server to the sign-in.";
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "%s", lastError.c_str());
            signInState = SignInState::Failed;
            disconnect();
            return false;
        }
        RakNet::Packet *packet = peer->Receive();
        if (!packet)
        {
            RakSleep(1);
            continue;
        }
        const unsigned char id = packet->data[0];
        if (id == ID_DISCONNECTION_NOTIFICATION || id == ID_CONNECTION_LOST)
        {
            if (lastError.empty())
                lastError = "Disconnected during connection attempt.";
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Server closed connection during sign-in.");
            connected = false;
            signInState = SignInState::Failed;
        }
        else if (id == VersionCheck::ID_MWNET_REFUSED)
        {
            std::string reason;
            lastError = VersionCheck::readRefusal(*packet, reason) ? reason : "The server refused the connection.";
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Sign-in refused: %s", lastError.c_str());
            signInState = SignInState::Failed;
            peer->DeallocatePacket(packet);
            disconnect();
            return false;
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
                // the main menu's Continue
                mwmp::gui::MainMenuButtons::rememberCharacter(serverAddr.ToString(true, ':'), Main::get().getLocalSystem()->playerName);
                system->setSignInPassword(""); // the hash is not kept once signed in
                peer->DeallocatePacket(packet);
                return true;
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
                    return false;
                }
                sendSignInProof();
            }
        }
        else if (id >= ID_USER_PACKET_ENUM)
            pendingPackets.push_back(std::vector<unsigned char>(packet->data, packet->data + packet->length));
        peer->DeallocatePacket(packet);
    }
    return false;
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

void Networking::preInit(std::vector<std::string> &content, Files::Collections &collections)
{
    PacketPreInit::PluginContainer checksums;
    std::vector<LoadedFile> luaFiles;
    std::vector<std::pair<std::string, std::vector<std::string>>> luaFileScripts;
    requiredMods.clear();
    requiredModProblems.clear();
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
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "tes3mp - Plugin not found", errmsg.c_str(), 0);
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

    PacketPreInit::PluginContainer checksumsResponse;
    bool done = false;
    while (!done)
    {
        RakNet::Packet *packet = peer->Receive();
        if (!packet)
        {
            RakSleep(500);
            continue;
        }

        RakNet::BitStream bsIn(&packet->data[0], packet->length, false);
        unsigned char packetId;
        bsIn.Read(packetId);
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
                    ? "Version mismatch: the server runs " + VersionCheck::describe(server) + ", your client runs "
                        + VersionCheck::describe(client) + ".\nClient and server must run the same version."
                    : "Version mismatch: the server refused the version of your client (" + VersionCheck::describe(client) + ").";
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "%s", lastError.c_str());
                connected = false;
                done = true;
                break;
            }
            case ID_GAME_PREINIT:
                bsIn.IgnoreBytes((unsigned) RakNet::RakNetGUID::size());
                packetPreInit.setChecksums(&checksumsResponse);
                packetPreInit.setRequiredMods(&requiredMods);
                packetPreInit.Packet(&bsIn, false);
                done = true;
                break;
        }

        peer->DeallocatePacket(packet);
    }

    if (!checksumsResponse.empty()) // something wrong
    {
        std::string errmsg = listDiscrepancies(checksums, checksumsResponse);
        std::string comparison = listComparison(checksums, checksumsResponse, true);

        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "%s", errmsg.c_str());
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "%s", comparison.c_str());
        lastError = errmsg;
        connected = false;
        return;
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
        if (!ActorProcessor::Process(*packet, actorList))
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Unhandled ActorPacket with identifier %i has arrived", packet->data[0]);
    }
    else if (objectPacketController.ContainsPacket(packet->data[0]))
    {
        if (!ObjectProcessor::Process(*packet, objectList))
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
    return connected;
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

    std::string message = "Connection refused by the server\n\n"
                          "This server does not allow purely client-side Lua mods (.omwscripts).\n\n"
                          "Conflicting mods:";
    for (const std::string& mod : clientOnlyMods)
        message += "\n- " + mod;
    message += "\n\nRemove them from your configuration (content= lines) to join this server.";

    MWBase::Environment::get().getWindowManager()->interactiveMessageBox(message, { "Leave the server" });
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
    lastError = "Connection refused: this server does not allow client-only mods (" + mods + ").";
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
