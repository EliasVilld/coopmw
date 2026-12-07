#ifndef OPENMW_SERVERAPI_HPP
#define OPENMW_SERVERAPI_HPP

#include "../Types.hpp"

#define SERVERAPI \
    {"LogMessage",                      ServerFunctions::LogMessage},\
    {"LogAppend",                       ServerFunctions::LogAppend},\
    \
    {"StopServer",                      ServerFunctions::StopServer},\
    {"AnswerControlCommand",            ServerFunctions::AnswerControlCommand},\
    {"SendControlEvent",                ServerFunctions::SendControlEvent},\
    \
    {"Kick",                            ServerFunctions::Kick},\
    {"BanAddress",                      ServerFunctions::BanAddress},\
    {"UnbanAddress",                    ServerFunctions::UnbanAddress},\
    \
    {"GetHandshakeName",                ServerFunctions::GetHandshakeName},\
    {"GetAccountName",                  ServerFunctions::GetAccountName},\
    {"GetCharacterName",                ServerFunctions::GetCharacterName},\
    {"SetCharacterName",                ServerFunctions::SetCharacterName},\
    {"GetHandshakeIntent",              ServerFunctions::GetHandshakeIntent},\
    {"SendSignInChallenge",             ServerFunctions::SendSignInChallenge},\
    {"GetSignInNonce",                  ServerFunctions::GetSignInNonce},\
    {"GetSignInProof",                  ServerFunctions::GetSignInProof},\
    {"AcceptSignIn",                    ServerFunctions::AcceptSignIn},\
    {"IsSignedIn",                      ServerFunctions::IsSignedIn},\
    {"RefuseConnection",                ServerFunctions::RefuseConnection},\
    \
    {"DoesFilePathExist",               ServerFunctions::DoesFilePathExist},\
    {"GetCaseInsensitiveFilename",      ServerFunctions::GetCaseInsensitiveFilename},\
    {"GetFolderFileCount",              ServerFunctions::GetFolderFileCount},\
    {"GetFolderFileName",               ServerFunctions::GetFolderFileName},\
    {"RenameFilePath",                  ServerFunctions::RenameFilePath},\
    {"GetDataPath",                     ServerFunctions::GetDataPath},\
    {"GetMillisecondsSinceServerStart", ServerFunctions::GetMillisecondsSinceServerStart},\
    {"GetOperatingSystemType",          ServerFunctions::GetOperatingSystemType},\
    {"GetArchitectureType",             ServerFunctions::GetArchitectureType},\
    {"GetServerVersion",                ServerFunctions::GetServerVersion},\
    {"GetProtocolVersion",              ServerFunctions::GetProtocolVersion},\
    {"GetAvgPing",                      ServerFunctions::GetAvgPing},\
    {"GetIP",                           ServerFunctions::GetIP},\
    {"GetMaxPlayers",                   ServerFunctions::GetMaxPlayers},\
    {"GetPort",                         ServerFunctions::GetPort},\
    {"HasPassword",                     ServerFunctions::HasPassword},\
    {"GetDataFileEnforcementState",     ServerFunctions::GetDataFileEnforcementState},\
    {"GetScriptErrorIgnoringState",     ServerFunctions::GetScriptErrorIgnoringState},\
    \
    {"SetGameMode",                     ServerFunctions::SetGameMode},\
    {"SetHostname",                     ServerFunctions::SetHostname},\
    {"SetServerPassword",               ServerFunctions::SetServerPassword},\
    {"SetMaxPlayers",                   ServerFunctions::SetMaxPlayers},\
    {"SetDataFileEnforcementState",     ServerFunctions::SetDataFileEnforcementState},\
    {"SetScriptErrorIgnoringState",     ServerFunctions::SetScriptErrorIgnoringState},\
    {"LogScriptError",                  ServerFunctions::LogScriptError},\
    {"SetRuleString",                   ServerFunctions::SetRuleString},\
    {"SetRuleValue",                    ServerFunctions::SetRuleValue},\
    \
    {"AddDataFileRequirement",          ServerFunctions::AddDataFileRequirement},    {"ClearRequiredMods",               ServerFunctions::ClearRequiredMods},    {"AddRequiredMod",                  ServerFunctions::AddRequiredMod},    {"AddRequiredModFile",              ServerFunctions::AddRequiredModFile},    {"AddRequiredModHash",              ServerFunctions::AddRequiredModHash},    {"SetRequiredModVersion",           ServerFunctions::SetRequiredModVersion},\
    {"GetSeenContentFileCrc",           ServerFunctions::GetSeenContentFileCrc},\
    \
    {"DoesFileExist",                   ServerFunctions::DoesFileExist},\
    {"GetModDir",                       ServerFunctions::GetModDir},\
    {"GetPluginEnforcementState",       ServerFunctions::GetPluginEnforcementState},\
    {"SetPluginEnforcementState",       ServerFunctions::SetPluginEnforcementState},\
    {"AddPluginHash",                   ServerFunctions::AddPluginHash}

class ServerFunctions
{
public:

    /**
    * \brief Write a log message with its own timestamp.
    *
    * It will have "[Script]:" prepended to it so as to mark it as a script-generated log message.
    *
    * \param level The logging level used (0 for LOG_VERBOSE, 1 for LOG_INFO, 2 for LOG_WARN,
    *              3 for LOG_ERROR, 4 for LOG_FATAL).
    * \param message The message logged.
    * \return void
    */
    static void LogMessage(unsigned short level, const char *message) noexcept;

    /**
    * \brief Write a log message without its own timestamp.
    *
    * It will have "[Script]:" prepended to it so as to mark it as a script-generated log message.
    *
    * \param level The logging level used (0 for LOG_VERBOSE, 1 for LOG_INFO, 2 for LOG_WARN,
    *              3 for LOG_ERROR, 4 for LOG_FATAL).
    * \param message The message logged.
    * \return void
    */
    static void LogAppend(unsigned short level, const char *message) noexcept;

    /**
    * \brief Shut down the server.
    *
    * \param code The shutdown code.
    * \return void
    */
    static void StopServer(int code) noexcept;

    /**
    * \brief Answer the command of the host's tools being handled, in OnControlCommand.
    *
    * \param succeeded Whether the command succeeded.
    * \param text The result as JSON, on one line, or the text of the error.
    * \return void
    */
    static void AnswerControlCommand(bool succeeded, const char *text) noexcept;

    /**
    * \brief Send an event to the connected tools of the host.
    *
    * \param event The event as a JSON object, on one line.
    * \return void
    */
    static void SendControlEvent(const char *event) noexcept;

    /**
    * \brief Kick a certain player from the server.
    *
    * \param pid The player ID.
    * \return void
    */
    static void Kick(unsigned short pid) noexcept;

    /**
    * \brief The character name given in the handshake of a player who signs in before the world loads
    *        (event OnPlayerSignInRequest).
    */
    static const char *GetHandshakeName(unsigned short pid) noexcept;

    /**
    * \brief The account of a player: the name signed in with (the handshake name), never changed afterwards.
    */
    static const char *GetAccountName(unsigned short pid) noexcept;

    /**
    * \brief The name of the character shown in game, as approved by the server scripts (empty: not set yet).
    */
    static const char *GetCharacterName(unsigned short pid) noexcept;

    /**
    * \brief Approves the name of the character shown in game. A base info sent later with another name is kept to
    *        this one and passed to the event OnPlayerCharacterName(pid, name). Send it with SendBaseInfo.
    */
    static void SetCharacterName(unsigned short pid, const char *name) noexcept;

    /**
    * \brief The intent given in the handshake: 0 legacy (Login/Register boxes once loaded), 1 create, 2 resume.
    */
    static int GetHandshakeIntent(unsigned short pid) noexcept;

    /**
    * \brief Send the account salt and a new nonce to a player who signs in. The answer comes with the
    *        event OnPlayerSignInProof. A message (such as "Wrong password.") asks the player to type the password
    *        again.
    */
    static void SendSignInChallenge(unsigned short pid, const char *salt, const char *message) noexcept;

    /**
    * \brief The nonce of the latest challenge (resume: the proof is SHA-256 of the stored hash then the nonce).
    */
    static const char *GetSignInNonce(unsigned short pid) noexcept;

    /**
    * \brief The proof sent by the player: the salted hash to store (create), or its mix with the nonce (resume).
    */
    static const char *GetSignInProof(unsigned short pid) noexcept;

    /**
    * \brief Complete the handshake of a player who signed in; the world then loads with the name of the handshake.
    */
    static void AcceptSignIn(unsigned short pid) noexcept;

    /**
    * \brief Whether this connection signed in before the world loaded (AcceptSignIn).
    */
    static bool IsSignedIn(unsigned short pid) noexcept;

    /**
    * \brief Close the connection of a player after telling the reason, shown by the client.
    */
    static void RefuseConnection(unsigned short pid, const char *reason) noexcept;

    /**
    * \brief Ban a certain IP address from the server.
    *
    * \param ipAddress The IP address.
    * \return void
    */
    static void BanAddress(const char *ipAddress) noexcept;

    /**
    * \brief Unban a certain IP address from the server.
    *
    * \param ipAddress The IP address.
    * \return void
    */
    static void UnbanAddress(const char *ipAddress) noexcept;

    /**
    * \brief Check whether a certain file path exists.
    *
    * This will be a case sensitive check on case sensitive filesystems.
    *
    * Whenever you want to enforce case insensitivity, use GetCaseInsensitiveFilename() instead.
    *
    * \return Whether the file exists or not.
    */
    static bool DoesFilePathExist(const char *filePath) noexcept;

    /**
    * \brief Get the first filename in a folder that has a case insensitive match with the filename
    * argument.
    *
    * This is used to retain case insensitivity when opening data files on Linux.
    *
    * \return The filename that matches.
    */
    static const char *GetCaseInsensitiveFilename(const char *folderPath, const char *filename) noexcept;

    /**
    * \brief List the regular files of a folder, sorted by name, and keep the list for GetFolderFileName().
    *
    * Paths and names are UTF-8 on every platform.
    *
    * \return The number of files listed (0 if the folder does not exist).
    */
    static unsigned int GetFolderFileCount(const char *folderPath) noexcept;

    /**
    * \brief Get a filename from the list made by the last call of GetFolderFileCount().
    *
    * \param index The index of the file, from 0.
    * \return The filename, or an empty string if the index is out of range.
    */
    static const char *GetFolderFileName(unsigned int index) noexcept;

    /**
    * \brief Rename or move a file. Paths are UTF-8 on every platform.
    *
    * A change of case only is allowed on case insensitive filesystems.
    *
    * \return Whether the file was renamed.
    */
    static bool RenameFilePath(const char *fromPath, const char *toPath) noexcept;

    /**
    * \brief Get the path of the server's data folder.
    *
    * \return The data path.
    */
    static const char *GetDataPath() noexcept;

    /**
    * \brief Get the milliseconds elapsed since the server was started.
    *
    * \return The time since the server's startup in milliseconds.
    */
    static unsigned int GetMillisecondsSinceServerStart() noexcept;

    /**
    * \brief Get the type of the operating system used by the server.
    *
    * Note: Currently, the type can be "Windows", "Linux", "OS X" or "Unknown OS".
    *
    * \return The type of the operating system.
    */
    static const char *GetOperatingSystemType() noexcept;

    /**
    * \brief Get the architecture type used by the server.
    *
    * Note: Currently, the type can be "64-bit", "32-bit", "ARMv#" or "Unknown architecture".
    *
    * \return The architecture type.
    */
    static const char *GetArchitectureType() noexcept;

    /**
    * \brief Get the TES3MP version of the server.
    *
    * \return The server version.
    */
    static const char *GetServerVersion() noexcept;

    /**
    * \brief Get the protocol version of the server.
    *
    * \return The protocol version.
    */
    static const char *GetProtocolVersion() noexcept;

    /**
    * \brief Get the average ping of a certain player.
    *
    * \param pid The player ID.
    * \return The average ping.
    */
    static int GetAvgPing(unsigned short pid) noexcept;

    /**
    * \brief Get the IP address of a certain player.
    *
    * \param pid The player ID.
    * \return The IP address.
    */
    static const char* GetIP(unsigned short pid) noexcept;

    /**
     * \brief Get the port used by the server.
     *
     * \return The port.
     */
    static unsigned short GetPort() noexcept;

    /**
     * \brief Get the maximum number of players.
     *
     * \return Max players
     */
    static unsigned int GetMaxPlayers() noexcept;

    /**
     * \brief Checking if the server requires a password to connect.
     *
     * \return Whether the server requires a password
     */
    static bool HasPassword() noexcept;

    /**
    * \brief Get the data file enforcement state of the server.
    *
    * If true, clients are required to use the same data files as set for the server.
    *
    * \return The enforcement state.
    */
    static bool GetDataFileEnforcementState() noexcept;

    /**
    * \brief Get the script error ignoring state of the server.
    *
    * If true, script errors will not crash the server.
    *
    * \return The script error ignoring state.
    */
    static bool GetScriptErrorIgnoringState() noexcept;

    /**
    * \brief Set the game mode of the server, as displayed in the server browser.
    *
    * \param gameMode The new game mode.
    * \return void
    */
    static void SetGameMode(const char* gameMode) noexcept;

    /**
    * \brief Set the name of the server, as displayed in the server browser.
    *
    * \param name The new name.
    * \return void
    */
    static void SetHostname(const char* name) noexcept;

    /**
    * \brief Set the password required to join the server.
    *
    * \param password The password.
    * \return void
    */
    static void SetServerPassword(const char *password) noexcept;

    /**
    * \brief Set the maximum number of players. Players already connected stay; a new connection beyond it
    *        is refused as "server full".
    *
    * \param maxPlayers The maximum number of players.
    * \return void
    */
    static void SetMaxPlayers(unsigned int maxPlayers) noexcept;

    /**
    * \brief Set the data file enforcement state of the server.
    *
    * If true, clients are required to use the same data files as set for the server.
    *
    * \param state The new enforcement state.
    * \return void
    */
    static void SetDataFileEnforcementState(bool state) noexcept;

    /**
    * \brief Set whether script errors should be ignored or not.
    *
    * If true, script errors will not crash the server, but could have any number
    * of unforeseen consequences, which is why this is a highly experimental
    * setting.
    *
    * \param state The new script error ignoring state.
    * \return void
    */
    static void SetScriptErrorIgnoringState(bool state) noexcept;

    /**
    * \brief Write a contained script error to the log.
    *
    * The same error coming back (same context, script and line) is only counted, the count being logged
    * once a minute at most.
    *
    * \param context What was running, e.g. "a handler of OnObjectPlace".
    * \param message The error and its stack.
    * \return void
    */
    static void LogScriptError(const char *context, const char *message) noexcept;

    /**
    * \brief Set a rule string for the server details displayed in the server browser.
    *
    * \param key The name of the rule.
    * \param value The string value of the rule.
    * \return void
    */
    static void SetRuleString(const char *key, const char *value) noexcept;

    /**
    * \brief Set a rule value for the server details displayed in the server browser.
    *
    * \param key The name of the rule.
    * \param value The numerical value of the rule.
    * \return void
    */
    static void SetRuleValue(const char *key, double value) noexcept;

    /**
     * \brief Add a data file and a corresponding CRC32 checksum to the data file loadout
     *        that connecting clients need to match.
     *
     * It can be used multiple times to set multiple checksums for the same data file.
     *
     * Note: If an empty string is provided for the checksum, a checksum will not be
     *       required for that data file.
     *
     * @param dataFilename The filename of the data file.
     * @param checksumString A string with the CRC32 checksum required.
     */
    static void AddDataFileRequirement(const char *dataFilename, const char *checksumString) noexcept;

    /**
     * \briefRemove every required mod (checked when a client connects, before its sign-in).
     */
    static void ClearRequiredMods() noexcept;

    /**
     * \briefAdd a required mod, its files then given by AddRequiredModFile.
     *
     * \param name The name shown to a player who lacks it.
     * \param link The address shown to that player (may be empty).
     */
    static void AddRequiredMod(const char *name, const char *link) noexcept;

    /**
     * \briefAdd a content file (a content= name, case ignored) to the last required mod added.
     */
    static void AddRequiredModFile(const char *fileName) noexcept;

    /**
     * \briefAdd an accepted CRC32 (decimal string) to the last file added; without one, any version is accepted.
     */
    static void AddRequiredModHash(const char *checksumString) noexcept;

    /**
     * \brief Set the version shown to players for the last required mod added (any text, empty: none).
     */
    static void SetRequiredModVersion(const char *version) noexcept;

    /**
     * \brief The CRC32 (decimal string) of a Lua content file as the last client that loads it sent it, or an
     * empty string when no client did.
     */
    static const char *GetSeenContentFileCrc(const char *fileName) noexcept;

    // All methods below are deprecated versions of methods from above

    static bool DoesFileExist(const char *filePath) noexcept;
    static const char *GetModDir() noexcept;
    static bool GetPluginEnforcementState() noexcept;
    static void SetPluginEnforcementState(bool state) noexcept;
    static void AddPluginHash(const char *pluginName, const char *checksumString) noexcept;
};

#endif //OPENMW_SERVERAPI_HPP
