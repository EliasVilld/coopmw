#include "Player.hpp"
#include "processors/ProcessorInitializer.hpp"
#include <RakPeer.h>
#include <Kbhit.h>

#include <components/misc/stringops.hpp>
#include <components/openmw-mp/GameLanguage.hpp>
#include <components/openmw-mp/NetworkMessages.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/Version.hpp>
#include <components/openmw-mp/VersionCheck.hpp>
#include <components/openmw-mp/Master/ServerDetails.hpp>
#include <components/openmw-mp/Packets/PacketPreInit.hpp>

#include <iostream>
#include <Script/Script.hpp>
#include <Script/API/TimerAPI.hpp>
#include <atomic>
#include <chrono>
#include <thread>
#include <csignal>
#include <unordered_set>

#include "ControlChannel.hpp"
#include "Networking.hpp"

#include <random>
#include "FineClock.hpp"
#include "MasterClient.hpp"
#include "Cell.hpp"
#include "CellController.hpp"
#include "processors/PlayerProcessor.hpp"
#include "processors/ActorProcessor.hpp"
#include "processors/ObjectProcessor.hpp"
#include "processors/WorldstateProcessor.hpp"

using namespace mwmp;

namespace
{
    // Connections whose ID_MWNET_VERSION matched ours, until their ID_GAME_PREINIT
    std::unordered_set<uint64_t> versionChecked;
}

Networking *Networking::sThis = 0;

static int currentMpNum = 0;
static bool dataFileEnforcementState = true;
static bool scriptErrorIgnoringState = false;
static std::atomic_bool killLoop = false;

Networking::Networking(RakNet::RakPeerInterface *peer) : mclient(nullptr)
{
    sThis = this;
    this->peer = peer;
    players = Players::getPlayers();

    CellController::create();

    systemPacketController = new SystemPacketController(peer);
    playerPacketController = new PlayerPacketController(peer);
    actorPacketController = new ActorPacketController(peer);
    objectPacketController = new ObjectPacketController(peer);
    worldstatePacketController = new WorldstatePacketController(peer);

    // Set send stream
    systemPacketController->SetStream(0, &bsOut);
    playerPacketController->SetStream(0, &bsOut);
    actorPacketController->SetStream(0, &bsOut);
    objectPacketController->SetStream(0, &bsOut);
    worldstatePacketController->SetStream(0, &bsOut);

    running = true;
    exitCode = 0;

    Script::Call<Script::CallbackIdentity("OnServerInit")>();

    serverPassword = TES3MP_DEFAULT_PASSW;

    ProcessorInitializer();

    // The actions a player waits for are relayed at once, as the clients send them, instead of at the next update of
    // CrabNet (up to 10 ms); their order within a channel stays the same
    // (the dynamic stats too: a healer sees the health of an ally change in time)
    for (RakNet::MessageID id :
         { ID_PLAYER_CAST, ID_PLAYER_SPELLS_ACTIVE, ID_PLAYER_ATTACK, ID_PLAYER_STATS_DYNAMIC })
        playerPacketController->GetPacket(id)->setPriority(IMMEDIATE_PRIORITY);
    for (RakNet::MessageID id : { ID_ACTOR_CAST, ID_ACTOR_SPELLS_ACTIVE, ID_ACTOR_ATTACK })
        actorPacketController->GetPacket(id)->setPriority(IMMEDIATE_PRIORITY);
    for (RakNet::MessageID id : { ID_OBJECT_ACTIVATE, ID_OBJECT_PLACE, ID_OBJECT_SPAWN, ID_OBJECT_DELETE,
             ID_OBJECT_LOCK, ID_OBJECT_TRAP, ID_DOOR_STATE, ID_CONTAINER, ID_OBJECT_HIT })
        objectPacketController->GetPacket(id)->setPriority(IMMEDIATE_PRIORITY);
}

Networking::~Networking()
{
    // Its thread uses the players; however the server ends, an error included
    if (mclient != nullptr)
        mclient->Stop();

    try
    {
        Script::Call<Script::CallbackIdentity("OnServerExit")>(false);
    }
    catch (const std::exception &e)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "The scripts failed while the server was stopping: %s", e.what());
    }

    // Only now: the scripts still use their timers when the server stops
    TimerAPI::Terminate();

    CellController::destroy();

    sThis = 0;
    delete systemPacketController;
    delete playerPacketController;
    delete actorPacketController;
    delete objectPacketController;
    delete worldstatePacketController;
}

void Networking::setServerPassword(std::string password) noexcept
{
    serverPassword = password.empty() ? TES3MP_DEFAULT_PASSW : password;
}

bool Networking::isPassworded() const
{
    return serverPassword != TES3MP_DEFAULT_PASSW;
}

void Networking::processSystemPacket(RakNet::Packet *packet)
{
    Player *player = Players::getPlayer(packet->guid);

    SystemPacket *myPacket = systemPacketController->GetPacket(packet->data[0]);

    if (packet->data[0] == ID_SYSTEM_HANDSHAKE)
    {
        myPacket->setSystem(&baseSystem);
        myPacket->Read();

        if (!myPacket->isPacketValid())
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "Invalid handshake packet from client at %s", packet->systemAddress.ToString());
            kickPlayer(player->guid);
            return;
        }

        if (player->isHandshaked())
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Wrong handshake with client at %s", packet->systemAddress.ToString());
            kickPlayer(player->guid);
            return;
        }

        if (baseSystem.serverPassword != serverPassword)
        {
            if (isPassworded())
            {
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Wrong server password used by client at %s",
                    packet->systemAddress.ToString());
                // The client is told why before the connection closes
                RakNet::BitStream refusal;
                VersionCheck::writeRefusal(refusal, VersionCheck::REFUSAL_WRONG_PASSWORD);
                peer->Send(&refusal, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, packet->systemAddress, false);
                kickPlayer(player->guid);
                return;
            }
            else
            {
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Client at %s tried to join using password, despite the server not being passworded",
                    packet->systemAddress.ToString());
            }
        }
        player->signIn = Player::SignInState();
        player->signIn.name = baseSystem.playerName;
        player->signIn.intent = baseSystem.connectIntent;
        if (baseSystem.connectIntent == BaseSystem::IntentLegacy)
        {
            // No character named: an older client, whose sign-in once loaded is gone
            refuseConnection(player, "This client cannot sign in a character: update it.");
            return;
        }
        // The server scripts check the name, then send the challenge or refuse (no password in this packet)
        player->signIn.pending = true;
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Sign-in of '%s' (intent %i) from client at %s",
            player->signIn.name.c_str(), (int) player->signIn.intent, packet->systemAddress.ToString());
        Script::Call<Script::CallbackIdentity("OnPlayerSignInRequest")>(player->getId());
        return;
    }

    if (packet->data[0] == ID_SYSTEM_SIGN_IN)
    {
        // A refused message is ignored with a warning (never a kick): only a proof to an open challenge is read
        myPacket->setSystem(&baseSystem);
        myPacket->Read();
        if (!myPacket->isPacketValid() || baseSystem.signIn.status != BaseSystem::SignIn::Proof
            || !player->signIn.pending || !player->signIn.challenged)
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Unexpected sign-in packet from client at %s ignored",
                packet->systemAddress.ToString());
            return;
        }
        player->signIn.challenged = false; // one proof per challenge
        player->signIn.proof = baseSystem.signIn.proof;
        baseSystem.signIn = BaseSystem::SignIn();
        Script::Call<Script::CallbackIdentity("OnPlayerSignInProof")>(player->getId());
        return;
    }
}

void Networking::sendSignInChallenge(Player *player, const std::string &salt, const std::string &message)
{
    if (!player->signIn.pending)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "SendSignInChallenge: player %i is not signing in", player->getId());
        return;
    }
    static const char hexDigits[] = "0123456789abcdef";
    std::random_device randomDevice;
    std::mt19937 generator(randomDevice());
    std::uniform_int_distribution<int> distribution(0, 15);
    std::string nonce;
    for (int i = 0; i < 32; ++i)
        nonce += hexDigits[distribution(generator)];

    player->signIn.salt = salt;
    player->signIn.nonce = nonce;
    player->signIn.proof.clear();
    player->signIn.challenged = true;

    BaseSystem system(player->guid);
    system.signIn.status = BaseSystem::SignIn::Challenge;
    system.signIn.salt = salt;
    system.signIn.nonce = nonce;
    system.signIn.message = message;
    SystemPacket *packet = systemPacketController->GetPacket(ID_SYSTEM_SIGN_IN);
    packet->setSystem(&system);
    packet->Send(player->guid);
    packet->setSystem(&baseSystem);
}

void Networking::acceptSignIn(Player *player)
{
    if (!player->signIn.pending)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "AcceptSignIn: player %i is not signing in", player->getId());
        return;
    }
    player->signIn.pending = false;
    player->signIn.challenged = false;
    player->signIn.accepted = true;
    player->signIn.proof.clear();
    player->setHandshake();

    BaseSystem system(player->guid);
    system.signIn.status = BaseSystem::SignIn::Accepted;
    SystemPacket *packet = systemPacketController->GetPacket(ID_SYSTEM_SIGN_IN);
    packet->setSystem(&system);
    packet->Send(player->guid);
    packet->setSystem(&baseSystem);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Sign-in of '%s' accepted", player->signIn.name.c_str());
}

void Networking::refuseConnection(Player *player, const std::string &reason)
{
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Connection of player %i refused: %s", player->getId(), reason.c_str());
    // The client is told why before the connection closes
    sendRefusal(player, reason);
    kickPlayer(player->guid);
    player->setLoadState(Player::KICKED);
}

void Networking::sendRefusal(Player *player, const std::string &reason)
{
    RakNet::BitStream refusal;
    VersionCheck::writeRefusal(refusal, reason);
    peer->Send(&refusal, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, player->guid, false);
}

void Networking::sendRefusalToAll(const std::string &reason)
{
    for (const auto &player : *Players::getPlayers())
        if (player.second != nullptr)
            sendRefusal(player.second, reason);
}

void Networking::processPlayerPacket(RakNet::Packet *packet)
{
    Player *player = Players::getPlayer(packet->guid);

    PlayerPacket *myPacket = playerPacketController->GetPacket(packet->data[0]);

    if (!player->isHandshaked())
    {
        player->incrementHandshakeAttempts();
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Have not completed handshake with client at %s", packet->systemAddress.ToString());
        LOG_APPEND(TimedLog::LOG_WARN, "- Attempts so far: %i", player->getHandshakeAttempts());

        if (player->getHandshakeAttempts() > 20)
            kickPlayer(player->guid, false);
        else if (player->getHandshakeAttempts() > 5)
            kickPlayer(player->guid, true);

        return;
    }

    if (packet->data[0] == ID_LOADED)
    {
        player->setLoadState(Player::LOADED);

        unsigned short pid = Players::getPlayer(packet->guid)->getId();
        Script::Call<Script::CallbackIdentity("OnPlayerConnect")>(pid);

        if (player->getLoadState() == Player::KICKED) // kicked inside in OnPlayerConnect
        {
            playerPacketController->GetPacket(ID_USER_DISCONNECTED)->setPlayer(Players::getPlayer(packet->guid));
            playerPacketController->GetPacket(ID_USER_DISCONNECTED)->Send(false);
            Players::deletePlayer(packet->guid);
            return;
        }
    }
    else if (packet->data[0] == ID_PLAYER_BASEINFO)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Received ID_PLAYER_BASEINFO about %s", player->npc.mName.c_str());

        myPacket->setPlayer(player);
        myPacket->Read();
        if (!myPacket->isPacketValid()) // truncated or oversized packet
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "Invalid ID_PLAYER_BASEINFO from %s was ignored", packet->systemAddress.ToString());
            return;
        }
        if (!player->characterName.empty() && player->npc.mName != player->characterName)
        {
            // Another character name: the server scripts accept it (SetCharacterName) or not; meanwhile the approved
            // name is kept, and given back to the client if refused
            const std::string asked = player->npc.mName;
            player->npc.mName = player->characterName;
            Script::Call<Script::CallbackIdentity("OnPlayerCharacterName")>(player->getId(), asked.c_str());
            if (player->npc.mName != asked)
                myPacket->Send(false);
        }
        myPacket->Send(true);
        // The others did not know this player yet when their level was loaded
        playerPacketController->GetPacket(ID_PLAYER_LEVEL)->setPlayer(player);
        playerPacketController->GetPacket(ID_PLAYER_LEVEL)->Send(true);
    }

    if (player->getLoadState() == Player::NOTLOADED)
        return;
    else if (player->getLoadState() == Player::LOADED)
    {
        player->setLoadState(Player::POSTLOADED);
        newPlayer(packet->guid);
        Script::Call<Script::CallbackIdentity("OnOtherPlayersSent")>(player->getId());
        return;
    }


    if (!PlayerProcessor::Process(*packet))
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Unhandled PlayerPacket with identifier %i has arrived", packet->data[0]);

}

void Networking::processActorPacket(RakNet::Packet *packet)
{
    Player *player = Players::getPlayer(packet->guid);

    if (!player->isHandshaked() || player->getLoadState() != Player::POSTLOADED)
        return;

    if (!ActorProcessor::Process(*packet, baseActorList))
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Unhandled ActorPacket with identifier %i has arrived", packet->data[0]);

}

void Networking::processObjectPacket(RakNet::Packet *packet)
{
    Player *player = Players::getPlayer(packet->guid);

    if (!player->isHandshaked() || player->getLoadState() != Player::POSTLOADED)
        return;

    if (!ObjectProcessor::Process(*packet, baseObjectList))
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Unhandled ObjectPacket with identifier %i has arrived", packet->data[0]);

}

void Networking::processWorldstatePacket(RakNet::Packet *packet)
{
    Player *player = Players::getPlayer(packet->guid);

    if (!player->isHandshaked() || player->getLoadState() != Player::POSTLOADED)
        return;

    if (!WorldstateProcessor::Process(*packet, baseWorldstate))
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Unhandled WorldstatePacket with identifier %i has arrived", packet->data[0]);

}

bool Networking::preInit(RakNet::Packet *packet, RakNet::BitStream &bsIn)
{
    if (packet->data[0] != ID_GAME_PREINIT)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "%s sent wrong first packet (ID_GAME_PREINIT was expected)",
                           packet->systemAddress.ToString());
        peer->CloseConnection(packet->systemAddress, true);
    }

    // A client that sent no version, or a refused one, does not get further
    if (versionChecked.erase(packet->guid.g) == 0)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "%s sent no accepted version before ID_GAME_PREINIT: connection closed",
            packet->systemAddress.ToString());
        peer->CloseConnection(packet->systemAddress, true);
        return false;
    }

    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Received ID_GAME_PREINIT from %s", packet->systemAddress.ToString());
    PacketPreInit::PluginContainer dataFiles;
    std::vector<LoadedFile> luaFiles;

    PacketPreInit packetPreInit(peer);
    packetPreInit.SetReadStream(&bsIn);
    packetPreInit.setChecksums(&dataFiles);
    packetPreInit.setLuaFiles(&luaFiles);
    packetPreInit.Read();

    if (!packetPreInit.isPacketValid() || dataFiles.empty())
    {
        LOG_APPEND(TimedLog::LOG_ERROR, "- Packet was invalid");
        peer->CloseConnection(packet->systemAddress, false); // close connection without notification
        return false;
    }

    auto dataFile = dataFiles.begin();
    if (samples.size() == dataFiles.size())
    {
        for (int i = 0; dataFile != dataFiles.end(); dataFile++, i++)
        {
            LOG_APPEND(TimedLog::LOG_INFO, "- idx: %i\tchecksum: %X\tfile: %s", i, dataFile->second[0], dataFile->first.c_str());
            // Check if the filenames match, ignoring case
            if (Misc::StringUtils::ciEqual(samples[i].first, dataFile->first))
            {
                auto &hashList = samples[i].second;
                // Proceed if no checksums have been listed for this dataFile on the server
                if (hashList.empty())
                    continue;
                auto it = find(hashList.begin(), hashList.end(), dataFile->second[0]);
                // Break the loop if the client's checksum isn't among those accepted by
                // the server
                if (it == hashList.end())
                    break;
            }
            else // name is incorrect
                break;
        }
    }
    RakNet::BitStream bs;
    packetPreInit.SetSendStream(&bs);
    // Every answer carries the required mods: the client shows what it lacks, or keeps the list
    packetPreInit.setRequiredMods(&requiredMods);

    // The required mods are checked among all the client's content files, data files and Lua files
    std::vector<LoadedFile> loadedFiles;
    for (const auto &file : dataFiles)
        loadedFiles.emplace_back(file.first, file.second.empty() ? 0u : file.second[0]);
    for (const auto &file : luaFiles)
    {
        LOG_APPEND(TimedLog::LOG_INFO, "- Lua file crc: %X\tfile: %s", file.second, file.first.c_str());
        loadedFiles.push_back(file);
        seenLuaFiles[Misc::StringUtils::lowerCase(file.first)] = file.second;
    }
    const std::vector<RequiredModProblem> modProblems = checkRequiredMods(requiredMods, loadedFiles);

    // If the loop above was broken, then the client's data files do not match the server's
    if (dataFileEnforcementState && dataFile != dataFiles.end())
    {
        LOG_APPEND(TimedLog::LOG_INFO, "- Client was not allowed to connect due to incompatible data files");
        packetPreInit.setChecksums(&samples);
        packetPreInit.Send(packet->systemAddress);
        peer->CloseConnection(packet->systemAddress, true);
    }
    else if (!modProblems.empty())
    {
        LOG_APPEND(TimedLog::LOG_INFO, "- Client was not allowed to connect due to missing required mods: %s",
            describeRequiredModProblems(requiredMods, modProblems).c_str());
        PacketPreInit::PluginContainer tmp;
        packetPreInit.setChecksums(&tmp);
        packetPreInit.Send(packet->systemAddress);
        peer->CloseConnection(packet->systemAddress, true);
    }
    else
    {
        LOG_APPEND(TimedLog::LOG_INFO, "- Client was allowed to connect");
        PacketPreInit::PluginContainer tmp;
        packetPreInit.setChecksums(&tmp);
        packetPreInit.Send(packet->systemAddress);
        Players::newPlayer(packet->guid); // create player if connection allowed
        for (const auto &file : dataFiles)
            if (Misc::StringUtils::ciEqual(file.first, GameLanguage::MASTER_FILE))
                Players::getPlayer(packet->guid)->gameLanguage = GameLanguage::ofChecksums(file.second);
        systemPacketController->SetStream(&bsIn, nullptr); // and request handshake
        systemPacketController->GetPacket(ID_SYSTEM_HANDSHAKE)->RequestData(packet->guid);
        return true;
    }

    return false;
}

void Networking::update(RakNet::Packet *packet, RakNet::BitStream &bsIn)
{
    if (systemPacketController->ContainsPacket(packet->data[0]))
    {
        systemPacketController->SetStream(&bsIn, nullptr);
        processSystemPacket(packet);
    }
    else if (playerPacketController->ContainsPacket(packet->data[0]))
    {
        playerPacketController->SetStream(&bsIn, nullptr);
        processPlayerPacket(packet);
    }
    else if (actorPacketController->ContainsPacket(packet->data[0]))
    {
        actorPacketController->SetStream(&bsIn, 0);
        processActorPacket(packet);
    }
    else if (objectPacketController->ContainsPacket(packet->data[0]))
    {
        objectPacketController->SetStream(&bsIn, 0);
        processObjectPacket(packet);
    }
    else if (worldstatePacketController->ContainsPacket(packet->data[0]))
    {
        worldstatePacketController->SetStream(&bsIn, 0);
        processWorldstatePacket(packet);
    }
    else
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Unhandled RakNet packet with identifier %i has arrived", packet->data[0]);
}

void Networking::newPlayer(RakNet::RakNetGUID guid)
{
    playerPacketController->GetPacket(ID_PLAYER_BASEINFO)->RequestData(guid);
    playerPacketController->GetPacket(ID_PLAYER_STATS_DYNAMIC)->RequestData(guid);
    playerPacketController->GetPacket(ID_PLAYER_POSITION)->RequestData(guid);
    playerPacketController->GetPacket(ID_PLAYER_CELL_CHANGE)->RequestData(guid);
    playerPacketController->GetPacket(ID_PLAYER_EQUIPMENT)->RequestData(guid);

    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Sending info about other players to %lu", guid.g);

    for (TPlayers::iterator pl = players->begin(); pl != players->end(); pl++) //sending other players to new player
    {
        // If we are iterating over the new player, don't send the packets below
        if (pl->first == guid) continue;

        // If an invalid key makes it into the Players map, ignore it
        else if (pl->first == RakNet::UNASSIGNED_CRABNET_GUID) continue;

        // if player not fully connected
        else if (pl->second == nullptr) continue;

        // If we are iterating over a player who has inputted their name, proceed
        else if (pl->second->getLoadState() == Player::POSTLOADED)
        {
            playerPacketController->GetPacket(ID_PLAYER_BASEINFO)->setPlayer(pl->second);
            playerPacketController->GetPacket(ID_PLAYER_STATS_DYNAMIC)->setPlayer(pl->second);
            playerPacketController->GetPacket(ID_PLAYER_ATTRIBUTE)->setPlayer(pl->second);
            playerPacketController->GetPacket(ID_PLAYER_SKILL)->setPlayer(pl->second);
            playerPacketController->GetPacket(ID_PLAYER_POSITION)->setPlayer(pl->second);
            playerPacketController->GetPacket(ID_PLAYER_CELL_CHANGE)->setPlayer(pl->second);
            playerPacketController->GetPacket(ID_PLAYER_EQUIPMENT)->setPlayer(pl->second);

            // Everything, not only what changed in the last packet of that player
            pl->second->exchangeFullInfo = true;
            playerPacketController->GetPacket(ID_PLAYER_BASEINFO)->Send(guid);
            playerPacketController->GetPacket(ID_PLAYER_STATS_DYNAMIC)->Send(guid);
            playerPacketController->GetPacket(ID_PLAYER_LEVEL)->setPlayer(pl->second);
            playerPacketController->GetPacket(ID_PLAYER_LEVEL)->Send(guid);
            playerPacketController->GetPacket(ID_PLAYER_ATTRIBUTE)->Send(guid);
            playerPacketController->GetPacket(ID_PLAYER_SKILL)->Send(guid);
            playerPacketController->GetPacket(ID_PLAYER_POSITION)->Send(guid);
            playerPacketController->GetPacket(ID_PLAYER_CELL_CHANGE)->Send(guid);
            playerPacketController->GetPacket(ID_PLAYER_EQUIPMENT)->Send(guid);
            pl->second->exchangeFullInfo = false;
            // tes3mp change (coop 0.52): class of each player already there
            if (!pl->second->charClass.mId.empty() || !pl->second->charClass.mName.empty())
            {
                playerPacketController->GetPacket(ID_PLAYER_CHARCLASS)->setPlayer(pl->second);
                playerPacketController->GetPacket(ID_PLAYER_CHARCLASS)->Send(guid);
            }
        }
    }

    LOG_APPEND(TimedLog::LOG_WARN, "- Done");

}

void Networking::disconnectPlayer(RakNet::RakNetGUID guid)
{
    Player *player = Players::getPlayer(guid);
    if (!player)
        return;
    Script::Call<Script::CallbackIdentity("OnPlayerDisconnect")>(player->getId());

    playerPacketController->GetPacket(ID_USER_DISCONNECTED)->setPlayer(player);
    playerPacketController->GetPacket(ID_USER_DISCONNECTED)->Send(true);
    Players::deletePlayer(guid);
}

PlayerPacketController *Networking::getPlayerPacketController() const
{
    return playerPacketController;
}

ActorPacketController *Networking::getActorPacketController() const
{
    return actorPacketController;
}

ObjectPacketController *Networking::getObjectPacketController() const
{
    return objectPacketController;
}

WorldstatePacketController *Networking::getWorldstatePacketController() const
{
    return worldstatePacketController;
}

BaseActorList *Networking::getReceivedActorList()
{
    return &baseActorList;
}

BaseObjectList *Networking::getReceivedObjectList()
{
    return &baseObjectList;
}

BaseWorldstate *Networking::getReceivedWorldstate()
{
    return &baseWorldstate;
}

int Networking::getCurrentMpNum()
{
    return currentMpNum;
}

void Networking::setCurrentMpNum(int value)
{
    currentMpNum = value;
}

int Networking::incrementMpNum()
{
    currentMpNum++;
    Script::Call<Script::CallbackIdentity("OnMpNumIncrement")>(currentMpNum);
    return currentMpNum;
}

bool Networking::getDataFileEnforcementState()
{
    return dataFileEnforcementState;
}

void Networking::setDataFileEnforcementState(bool state)
{
    dataFileEnforcementState = state;
}

bool Networking::getScriptErrorIgnoringState()
{
    return scriptErrorIgnoringState;
}

void Networking::setScriptErrorIgnoringState(bool state)
{
    scriptErrorIgnoringState = state;
}

const Networking &Networking::get()
{
    return *sThis;
}


Networking *Networking::getPtr()
{
    return sThis;
}

RakNet::SystemAddress Networking::getSystemAddress(RakNet::RakNetGUID guid)
{
    return peer->GetSystemAddressFromGuid(guid);
}

void Networking::stopServer(int code)
{
    running = false;
    exitCode = code;
}

void signalHandler(int signum) 
{
    std::cout << "Interrupt signal (" << signum << ") received.\n";
    //15 is SIGTERM(Normal OS stop call), 2 is SIGINT(Ctrl+C)
    if(signum == 15 || signum == 2)
    {
        killLoop = true;
    }
}

void Networking::setControlChannel(ControlChannel *channel)
{
    controlChannel = channel;
}

ControlChannel *Networking::getControlChannel() const
{
    return controlChannel;
}

#ifdef _WIN32
// Called in a thread of its own
static BOOL WINAPI consoleHandler(DWORD event)
{
    killLoop = true;
    // Windows ends the process when this returns, unless the keyboard sent the event: the main thread ends it first, once
    // everything is saved. Windows doesn't wait more than a few seconds.
    if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT)
        Sleep(INFINITE);
    return TRUE;
}
#endif

int Networking::mainLoop()
{
    RakNet::Packet *packet;

#ifdef _WIN32
    const FineClock fineClock; // the pauses below last 1 ms, not 15.6
    SetConsoleCtrlHandler(consoleHandler, TRUE);
#else
    struct sigaction sigIntHandler;
    
    sigIntHandler.sa_handler = signalHandler;
    sigemptyset(&sigIntHandler.sa_mask);
    sigIntHandler.sa_flags = 0;
#endif
    
    while (running && !killLoop)
    {
#ifndef _WIN32
        sigaction(SIGTERM, &sigIntHandler, NULL);
        sigaction(SIGINT, &sigIntHandler, NULL);
#endif
        if (kbhit() && getch() == '\n')
            break;
        for (packet=peer->Receive(); packet; peer->DeallocatePacket(packet), packet=peer->Receive())
        {
            if (getMasterClient()->Process(packet))
                continue;

            switch (packet->data[0])
            {
                case ID_REMOTE_DISCONNECTION_NOTIFICATION:
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Client at %s has disconnected", packet->systemAddress.ToString());
                    break;
                case ID_REMOTE_CONNECTION_LOST:
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Client at %s has lost connection", packet->systemAddress.ToString());
                    break;
                case ID_REMOTE_NEW_INCOMING_CONNECTION:
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Client at %s has connected", packet->systemAddress.ToString());
                    break;
                case ID_CONNECTION_REQUEST_ACCEPTED:    // client to server
                {
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Our connection request has been accepted");
                    break;
                }
                case ID_NEW_INCOMING_CONNECTION:
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "A connection is incoming from %s", packet->systemAddress.ToString());
                    break;
                case ID_NO_FREE_INCOMING_CONNECTIONS:
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "The server is full");
                    break;
                case ID_DISCONNECTION_NOTIFICATION:
                    versionChecked.erase(packet->guid.g); // version check state of this connection
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN,  "Client at %s has disconnected", packet->systemAddress.ToString());
                    disconnectPlayer(packet->guid);
                    break;
                case ID_CONNECTION_LOST:
                    versionChecked.erase(packet->guid.g); // version check state of this connection
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Client at %s has lost connection", packet->systemAddress.ToString());
                    disconnectPlayer(packet->guid);
                    break;
                case VersionCheck::ID_MWNET_VERSION:
                {
                    // Version check, first packet of a client; a mismatch is answered with our version, then refused
                    VersionCheck::Info client;
                    const VersionCheck::Info server = VersionCheck::own();
                    const bool valid = VersionCheck::read(*packet, client);
                    if (valid && VersionCheck::matches(client, server))
                    {
                        versionChecked.insert(packet->guid.g);
                        break;
                    }
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Connection refused from %s: the client runs %s, the server runs %s",
                        packet->systemAddress.ToString(), valid ? VersionCheck::describe(client).c_str() : "an unreadable version",
                        VersionCheck::describe(server).c_str());
                    RakNet::BitStream answer;
                    VersionCheck::write(answer, server);
                    peer->Send(&answer, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, packet->systemAddress, false);
                    peer->CloseConnection(packet->systemAddress, true);
                    break;
                }
                case ID_ADVERTISE_SYSTEM: // details asked by a server browser (ServerDetails), never a game packet
                    answerDetailsRequest(packet);
                    break;
                case ID_SND_RECEIPT_ACKED:
                case ID_CONNECTED_PING:
                case ID_UNCONNECTED_PING:
                    break;
                default:
                {
                    RakNet::BitStream bsIn(&packet->data[1], packet->length - 1, false);
                    bsIn.IgnoreBytes((unsigned int) RakNet::RakNetGUID::size()); // Ignore GUID from received packet


                    if (Players::doesPlayerExist(packet->guid))
                        update(packet, bsIn);
                    else
                        preInit(packet, bsIn);
                    break;
                }
            }
        }
        TimerAPI::Tick();
        if (controlChannel)
            controlChannel->poll();
        updateMasterClient();
        updatePingResponse(); // tes3mp change (coop 0.52): players, maximum and password as they are now
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    return exitCode;
}

void Networking::kickPlayer(RakNet::RakNetGUID guid, bool sendNotification)
{
    peer->CloseConnection(guid, sendNotification);
}

void Networking::banAddress(const char *ipAddress)
{
    peer->AddToBanList(ipAddress);

    // The network no longer hears the players of this address: tell them, instead of letting them wait for an answer
    for (const auto &player : *Players::getPlayers())
    {
        if (player.second == nullptr || !peer->IsBanned(getSystemAddress(player.first).ToString(false)))
            continue;
        sendRefusal(player.second, VersionCheck::REFUSAL_BANNED);
        kickPlayer(player.first);
    }
}

void Networking::unbanAddress(const char *ipAddress)
{
    peer->RemoveFromBanList(ipAddress);
}

unsigned short Networking::numberOfConnections() const
{
    return peer->NumberOfConnections();
}

unsigned int Networking::maxConnections() const
{
    return peer->GetMaximumIncomingConnections();
}

void Networking::setMaxConnections(unsigned int count)
{
    peer->SetMaximumIncomingConnections((unsigned short) count);
}

int Networking::getAvgPing(RakNet::AddressOrGUID addr) const
{
    return peer->GetAveragePing(addr);
}

unsigned short Networking::getPort() const
{
    return peer->GetMyBoundAddress().GetPort();
}

void Networking::updateMasterClient()
{
    // Its thread never reads the players, which change here
    const auto now = std::chrono::steady_clock::now();
    if (mclient == nullptr || now < nextMasterUpdate)
        return;
    nextMasterUpdate = now + std::chrono::seconds(1);

    std::vector<std::string> names;
    for (const auto &player : *players)
        if (!player.second->npc.mName.empty())
            names.push_back(player.second->npc.mName);
    mclient->SetPlayers(static_cast<unsigned>(players->size()));
    mclient->SetPlayerNames(names);
}

MasterClient *Networking::getMasterClient()
{
    return mclient;
}

void Networking::InitQuery(std::string queryAddr, unsigned short queryPort)
{
    mclient = new MasterClient(peer, queryAddr, queryPort);
}

// tes3mp change (coop 0.52): longest description given in the ping answer; the whole answer stays under the
// 400 bytes of RakNet's offline data (MAX_OFFLINE_DATA_LENGTH), the server name being cut first
static const std::size_t PING_DESCRIPTION_MAX = 160;
static const std::size_t PING_RESPONSE_MAX = 399;

static std::string cutUtf8(const std::string &text, std::size_t length)
{
    if (text.size() <= length)
        return text;
    while (length > 0 && (static_cast<unsigned char>(text[length]) & 0xC0) == 0x80)
        --length;
    return text.substr(0, length);
}

void Networking::setPingName(const std::string &name)
{
    pingName = name;
    updatePingResponse();
}

void Networking::setDescription(const std::string &description)
{
    std::string text = description;
    for (char &c : text)
        if (static_cast<unsigned char>(c) < 0x20 && c != '\n')
            c = ' ';
    this->description = text;
    pingDescription = cutUtf8(text, PING_DESCRIPTION_MAX);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server description set (%u bytes)", (unsigned) pingDescription.size());
    updatePingResponse();
}

void Networking::setGameMode(const std::string &mode)
{
    gameMode = mode;
}

void Networking::setRule(const std::string &key, const std::string &value)
{
    if (key == "description") // shown on its own
        return;
    for (auto &rule : rules)
    {
        if (rule.first == key)
        {
            rule.second = value;
            return;
        }
    }
    rules.emplace_back(key, value);
}

void Networking::answerDetailsRequest(RakNet::Packet *packet)
{
    unsigned page = 0;
    const std::string message(reinterpret_cast<const char *>(packet->data + 1), packet->length - 1);
    if (!ServerDetails::readRequest(message, page))
        return;

    ServerDetails details;
    details.version = TES3MP_VERSION;
    details.protocol = TES3MP_PROTO_VERSION;
    details.name = pingName;
    details.description = description;
    details.gameMode = gameMode;
    details.maxPlayers = (int) maxConnections();
    details.passworded = isPassworded();
    for (const auto &player : *players)
        if (player.second != nullptr && !player.second->npc.mName.empty())
            details.players.push_back(player.second->npc.mName);
    details.rules = rules;
    for (const RequiredMod &mod : requiredMods)
    {
        std::vector<std::string> files;
        for (const RequiredModFile &file : mod.files)
            files.push_back(file.name);
        details.mods.push_back({ mod.name, requiredModVersion(mod), mod.link, contentFileTypes(files) });
    }

    const std::string answer = ServerDetails::page(details.write(), page);
    if (answer.empty())
        return;
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_VERBOSE, "Server details: page %u (%u bytes) sent to %s", page,
        (unsigned) answer.size(), packet->systemAddress.ToString());
    peer->AdvertiseSystem(packet->systemAddress.ToString(false), packet->systemAddress.GetPort(), answer.c_str(),
        (int) answer.size());
}

void Networking::updatePingResponse()
{
    std::string head = std::string(TES3MP_PING_RESPONSE) + "|" + std::to_string(maxConnections()) + "|"
        + (isPassworded() ? "1" : "0") + "|" + std::to_string(players->size()) + "|"
        + std::to_string(pingDescription.size()) + "|" + pingDescription + "|";
    std::string response = head + cutUtf8(pingName, head.size() < PING_RESPONSE_MAX ? PING_RESPONSE_MAX - head.size() : 0);
    if (response == pingResponse)
        return;
    pingResponse = response;
    peer->SetOfflinePingResponse(pingResponse.c_str(), (unsigned int) pingResponse.size());
}

void Networking::postInit()
{
    Script::Call<Script::CallbackIdentity("OnRequestDataFileList")>();
    Script::Call<Script::CallbackIdentity("OnServerPostInit")>();
    announceGameLanguage();
}

// The language the scripts declared, else the one of the official files required: shown by the server browser
void Networking::announceGameLanguage()
{
    for (const auto &rule : rules)
        if (rule.first == GameLanguage::RULE && !rule.second.empty())
            return;
    if (!dataFileEnforcementState)
        return;
    for (const auto &sample : samples)
    {
        if (!Misc::StringUtils::ciEqual(sample.first, GameLanguage::MASTER_FILE))
            continue;
        const std::string language = GameLanguage::ofChecksums(sample.second);
        if (language.empty())
            return;
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Game language of the required data files: %s", language.c_str());
        setRule(GameLanguage::RULE, language);
        if (mclient != nullptr)
            mclient->SetRuleString(GameLanguage::RULE, language);
    }
}

PacketPreInit::PluginContainer &Networking::getSamples()
{
    return samples;
}

RequiredModList &Networking::getRequiredMods()
{
    return requiredMods;
}

std::map<std::string, uint32_t> &Networking::getSeenLuaFiles()
{
    return seenLuaFiles;
}
