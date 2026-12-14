#include "Server.hpp"

#include <algorithm>
#include <filesystem>
#include <sstream>
#include <vector>

#include <components/files/conversion.hpp>

#include <components/misc/stringops.hpp>
#include <components/openmw-mp/NetworkMessages.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/Version.hpp>
#include <components/openmw-mp/VersionCheck.hpp>

#include <apps/openmw-mp/Script/ScriptFunctions.hpp>
#include <apps/openmw-mp/ControlChannel.hpp>
#include <apps/openmw-mp/Networking.hpp>
#include <apps/openmw-mp/MasterClient.hpp>
#include <Script/Script.hpp>

static std::string tempFilename;
static std::vector<std::string> folderFileNames;
static std::chrono::high_resolution_clock::time_point startupTime = std::chrono::high_resolution_clock::now();

void ServerFunctions::LogMessage(unsigned short level, const char *message)
{
    LOG_MESSAGE_SIMPLE(level, "[Script]: %s", message);
}

void ServerFunctions::LogAppend(unsigned short level, const char *message)
{
    LOG_APPEND(level, "[Script]: %s", message);
}

void ServerFunctions::StopServer(int code)
{
    mwmp::Networking::getPtr()->stopServer(code);
}

void ServerFunctions::AnswerControlCommand(bool succeeded, const char *text)
{
    if (mwmp::ControlChannel *channel = mwmp::Networking::getPtr()->getControlChannel())
        channel->answer(succeeded, text);
}

void ServerFunctions::SendControlEvent(const char *event)
{
    if (mwmp::ControlChannel *channel = mwmp::Networking::getPtr()->getControlChannel())
        channel->sendEvent(event);
}

void ServerFunctions::Kick(unsigned short pid)
{
    Player *player;
    GET_PLAYER(pid, player,);

    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Kicking player %s (%i)", player->npc.mName.c_str(), player->getId());
    mwmp::Networking::getPtr()->sendRefusal(player, mwmp::VersionCheck::REFUSAL_KICKED);
    mwmp::Networking::getPtr()->kickPlayer(player->guid);
    player->setLoadState(Player::KICKED);
}

void ServerFunctions::KickBanned(unsigned short pid)
{
    Player *player;
    GET_PLAYER(pid, player,);

    // The client shows the first reason it is sent
    mwmp::Networking::getPtr()->sendRefusal(player, mwmp::VersionCheck::REFUSAL_BANNED);
    Kick(pid);
}

const char *ServerFunctions::GetHandshakeName(unsigned short pid)
{
    Player *player;
    GET_PLAYER(pid, player, "");
    return player->signIn.name.c_str();
}

const char *ServerFunctions::GetAccountName(unsigned short pid)
{
    Player *player;
    GET_PLAYER(pid, player, "");
    return player->signIn.name.c_str();
}

const char *ServerFunctions::GetGameLanguage(unsigned short pid)
{
    Player *player;
    GET_PLAYER(pid, player, "");
    return player->gameLanguage.c_str();
}

const char *ServerFunctions::GetCharacterName(unsigned short pid)
{
    Player *player;
    GET_PLAYER(pid, player, "");
    return player->characterName.c_str();
}

void ServerFunctions::SetCharacterName(unsigned short pid, const char *name)
{
    Player *player;
    GET_PLAYER(pid, player,);
    player->characterName = name != nullptr ? name : "";
    if (!player->characterName.empty())
        player->npc.mName = player->characterName;
}

int ServerFunctions::GetHandshakeIntent(unsigned short pid)
{
    Player *player;
    GET_PLAYER(pid, player, 0);
    return player->signIn.intent;
}

void ServerFunctions::SendSignInChallenge(unsigned short pid, const char *salt, const char *message)
{
    Player *player;
    GET_PLAYER(pid, player,);
    mwmp::Networking::getPtr()->sendSignInChallenge(player, salt != nullptr ? salt : "",
        message != nullptr ? message : "");
}

const char *ServerFunctions::GetSignInNonce(unsigned short pid)
{
    Player *player;
    GET_PLAYER(pid, player, "");
    return player->signIn.nonce.c_str();
}

const char *ServerFunctions::GetSignInProof(unsigned short pid)
{
    Player *player;
    GET_PLAYER(pid, player, "");
    return player->signIn.proof.c_str();
}

void ServerFunctions::AcceptSignIn(unsigned short pid)
{
    Player *player;
    GET_PLAYER(pid, player,);
    mwmp::Networking::getPtr()->acceptSignIn(player);
}

bool ServerFunctions::IsSignedIn(unsigned short pid)
{
    Player *player;
    GET_PLAYER(pid, player, false);
    return player->signIn.accepted;
}

void ServerFunctions::RefuseConnection(unsigned short pid, const char *reason)
{
    Player *player;
    GET_PLAYER(pid, player,);
    mwmp::Networking::getPtr()->refuseConnection(player, reason != nullptr ? reason : "");
}

void ServerFunctions::BanAddress(const char *ipAddress)
{
    mwmp::Networking::getPtr()->banAddress(ipAddress);
}

void ServerFunctions::UnbanAddress(const char *ipAddress)
{
    mwmp::Networking::getPtr()->unbanAddress(ipAddress);
}

// Paths from scripts are UTF-8: convert them, so that non-ASCII names (localised cell names) are found on Windows,
// where the narrow path strings use the system code page instead
bool ServerFunctions::DoesFilePathExist(const char *filePath)
{
    std::error_code error;
    return std::filesystem::exists(Files::pathFromUnicodeString(filePath), error);
}

const char *ServerFunctions::GetCaseInsensitiveFilename(const char *folderPath, const char *filename)
{
    std::error_code error;
    const std::filesystem::path folder = Files::pathFromUnicodeString(folderPath);
    if (!std::filesystem::exists(folder, error)) return "invalid";

    for (std::filesystem::directory_iterator itr(folder, error), end; !error && itr != end; itr.increment(error))
    {
        const std::string entryName = Files::pathToUnicodeString(itr->path().filename());
        if (Misc::StringUtils::ciEqual(entryName, filename))
        {
            tempFilename = entryName;
            return tempFilename.c_str();
        }
    }
    return "invalid";
}

unsigned int ServerFunctions::GetFolderFileCount(const char *folderPath)
{
    folderFileNames.clear();
    std::error_code error;
    const std::filesystem::path folder = Files::pathFromUnicodeString(folderPath);
    for (std::filesystem::directory_iterator itr(folder, error), end; !error && itr != end; itr.increment(error))
    {
        std::error_code typeError;
        if (itr->is_regular_file(typeError))
            folderFileNames.push_back(Files::pathToUnicodeString(itr->path().filename()));
    }
    std::sort(folderFileNames.begin(), folderFileNames.end());
    return static_cast<unsigned int>(folderFileNames.size());
}

const char *ServerFunctions::GetFolderFileName(unsigned int index)
{
    if (index >= folderFileNames.size()) return "";
    return folderFileNames[index].c_str();
}

bool ServerFunctions::RenameFilePath(const char *fromPath, const char *toPath)
{
    std::error_code error;
    std::filesystem::rename(Files::pathFromUnicodeString(fromPath), Files::pathFromUnicodeString(toPath), error);
    return !error;
}

const char* ServerFunctions::GetDataPath()
{
    return Script::GetModDir();
}

unsigned int ServerFunctions::GetMillisecondsSinceServerStart()
{
    std::chrono::high_resolution_clock::time_point currentTime = std::chrono::high_resolution_clock::now();
    std::chrono::milliseconds milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(currentTime - startupTime);
    return milliseconds.count();
}

const char *ServerFunctions::GetOperatingSystemType()
{
    static const std::string operatingSystemType = Utils::getOperatingSystemType();
    return operatingSystemType.c_str();
}

const char *ServerFunctions::GetArchitectureType()
{
    static const std::string architectureType = Utils::getArchitectureType();
    return architectureType.c_str();
}

const char *ServerFunctions::GetServerVersion()
{
    return TES3MP_VERSION;
}

const char *ServerFunctions::GetProtocolVersion()
{
    static std::string version = std::to_string(TES3MP_PROTO_VERSION);
    return version.c_str();
}

int ServerFunctions::GetAvgPing(unsigned short pid)
{
    Player *player;
    GET_PLAYER(pid, player, -1);
    return mwmp::Networking::get().getAvgPing(player->guid);
}

const char *ServerFunctions::GetIP(unsigned short pid)
{
    Player *player;
    GET_PLAYER(pid, player, "");
    RakNet::SystemAddress addr = mwmp::Networking::getPtr()->getSystemAddress(player->guid);
    return addr.ToString(false);
}

unsigned short ServerFunctions::GetPort()
{
    return mwmp::Networking::get().getPort();
}

unsigned int ServerFunctions::GetMaxPlayers()
{
    return mwmp::Networking::get().maxConnections();
}

bool ServerFunctions::HasPassword()
{
    return mwmp::Networking::get().isPassworded();
}

bool ServerFunctions::GetDataFileEnforcementState()
{
    return mwmp::Networking::getPtr()->getDataFileEnforcementState();
}

bool ServerFunctions::GetScriptErrorIgnoringState()
{
    return mwmp::Networking::getPtr()->getScriptErrorIgnoringState();
}

void ServerFunctions::SetGameMode(const char *gameMode)
{
    mwmp::Networking::getPtr()->setGameMode(gameMode); // tes3mp change (coop 0.52): server details, master or not
    if (mwmp::Networking::getPtr()->getMasterClient())
        mwmp::Networking::getPtr()->getMasterClient()->SetModname(gameMode);
}

void ServerFunctions::SetHostname(const char *name)
{
    if (mwmp::Networking::getPtr()->getMasterClient())
        mwmp::Networking::getPtr()->getMasterClient()->SetHostname(name);
}

void ServerFunctions::SetServerPassword(const char *password)
{
    mwmp::Networking::getPtr()->setServerPassword(password);
}

void ServerFunctions::SetMaxPlayers(unsigned int maxPlayers)
{
    mwmp::Networking::getPtr()->setMaxConnections(maxPlayers);
}

void ServerFunctions::SetDataFileEnforcementState(bool state)
{
    mwmp::Networking::getPtr()->setDataFileEnforcementState(state);
}

void ServerFunctions::SetScriptErrorIgnoringState(bool state)
{
    mwmp::Networking::getPtr()->setScriptErrorIgnoringState(state);
}

void ServerFunctions::LogScriptError(const char *context, const char *message)
{
    ScriptErrors::report(context, message);
}

void ServerFunctions::SetRuleString(const char *key, const char *value)
{
    // tes3mp change (coop 0.52): the free "description" rule is also given in our answer to pings (server browser)
    if (std::string(key) == "description")
        mwmp::Networking::getPtr()->setDescription(value);
    mwmp::Networking::getPtr()->setRule(key, value); // tes3mp change (coop 0.52): server details, master or not
    auto mc = mwmp::Networking::getPtr()->getMasterClient();
    if (mc)
        mc->SetRuleString(key, value);
}

void ServerFunctions::SetRuleValue(const char *key, double value)
{
    // tes3mp change (coop 0.52): server details, master or not (integers without decimals)
    std::ostringstream text;
    text << value;
    mwmp::Networking::getPtr()->setRule(key, text.str());
    auto mc = mwmp::Networking::getPtr()->getMasterClient();
    if (mc)
        mc->SetRuleValue(key, value);
}

void ServerFunctions::ClearRequiredMods()
{
    mwmp::Networking::getPtr()->getRequiredMods().clear();
}

void ServerFunctions::AddRequiredMod(const char *name, const char *link)
{
    auto &mods = mwmp::Networking::getPtr()->getRequiredMods();
    if (mods.size() >= mwmp::RequiredModLimits::maxMods)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "Too many required mods, %s ignored", name);
        return;
    }
    mods.push_back({ name, link, {}, {} });
}

void ServerFunctions::AddRequiredModFile(const char *fileName)
{
    auto &mods = mwmp::Networking::getPtr()->getRequiredMods();
    if (mods.empty() || mods.back().files.size() >= mwmp::RequiredModLimits::maxFilesPerMod)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "Required mod file %s ignored (no mod, or too many files)", fileName);
        return;
    }
    mods.back().files.push_back({ fileName, {} });
}

void ServerFunctions::SetRequiredModVersion(const char *version)
{
    auto &mods = mwmp::Networking::getPtr()->getRequiredMods();
    if (mods.empty())
        return;
    mods.back().version = std::string(version).substr(0, mwmp::RequiredModLimits::maxVersionLength);
}

void ServerFunctions::AddRequiredModHash(const char *checksumString)
{
    auto &mods = mwmp::Networking::getPtr()->getRequiredMods();
    if (mods.empty() || mods.back().files.empty()
        || mods.back().files.back().hashes.size() >= mwmp::RequiredModLimits::maxHashesPerFile)
        return;
    try
    {
        mods.back().files.back().hashes.push_back(static_cast<uint32_t>(std::stoul(checksumString)));
    }
    catch (const std::exception &)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "Wrong required mod hash %s", checksumString);
    }
}

const char *ServerFunctions::GetSeenContentFileCrc(const char *fileName)
{
    static std::string result;
    const auto &seen = mwmp::Networking::getPtr()->getSeenLuaFiles();
    const auto it = seen.find(Misc::StringUtils::lowerCase(fileName));
    result = it == seen.end() ? std::string() : std::to_string(it->second);
    return result.c_str();
}

static void addChecksum(mwmp::PacketPreInit::HashList &checksums, const char *checksum)
{
    try
    {
        checksums.push_back(static_cast<unsigned>(std::stoul(checksum)));
    }
    catch (const std::exception &)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "Wrong data file checksum %s", checksum);
    }
}

void ServerFunctions::AddDataFileRequirement(const char *dataFilename, const char *checksumString)
{
    auto &samples = mwmp::Networking::getPtr()->getSamples();
    
    auto it = std::find_if(samples.begin(), samples.end(), [&dataFilename](mwmp::PacketPreInit::PluginPair &item) {
        return item.first == dataFilename;
    });

    if (it != samples.end())
    {
        // If this is a filename we've added before, ensure our new checksumString for it isn't empty
        if (strlen(checksumString) != 0)
            addChecksum(it->second, checksumString);
    }
    else
    {
        mwmp::PacketPreInit::HashList checksumList;

        if (strlen(checksumString) != 0)
            addChecksum(checksumList, checksumString);
        samples.emplace_back(dataFilename, checksumList);

        auto masterClient = mwmp::Networking::getPtr()->getMasterClient();
        
        if (masterClient)
            masterClient->PushPlugin({dataFilename, checksumList.empty() ? 0 : checksumList.front()});
    }
}

// All methods below are deprecated versions of methods from above

bool ServerFunctions::DoesFileExist(const char *filePath)
{
    return DoesFilePathExist(filePath);
}

const char* ServerFunctions::GetModDir()
{
    return GetDataPath();
}

bool ServerFunctions::GetPluginEnforcementState()
{
    return mwmp::Networking::getPtr()->getDataFileEnforcementState();
}

void ServerFunctions::SetPluginEnforcementState(bool state)
{
    SetDataFileEnforcementState(state);
}

void ServerFunctions::AddPluginHash(const char *pluginName, const char *checksumString)
{
    AddDataFileRequirement(pluginName, checksumString);
}
