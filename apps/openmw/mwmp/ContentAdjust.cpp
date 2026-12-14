#include "ContentAdjust.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>

#include <components/misc/strings/algorithm.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/Utils.hpp>

#include "GUI/Localization.hpp"
#include "GuiController.hpp"
#include "LocalPlayer.hpp"
#include "Main.hpp"
#include "Networking.hpp"
#include "SecretStore.hpp"

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#else
#include <unistd.h>
#endif

namespace mwmp::ContentAdjust
{
    namespace
    {
        std::string extensionOf(const std::string& file)
        {
            const std::string ext = std::filesystem::path(file).extension().string();
            return ext.empty() ? ext : ext.substr(1);
        }

        bool isLuaFile(const std::string& file)
        {
            return Misc::StringUtils::ciEqual(extensionOf(file), "omwscripts");
        }

        // From 1, 0: not in the list
        std::size_t placeOf(const std::vector<std::string>& files, const std::string& name)
        {
            for (std::size_t i = 0; i < files.size(); ++i)
                if (Misc::StringUtils::ciEqual(files[i], name))
                    return i + 1;
            return 0;
        }

        bool listed(const std::vector<std::string>& files, const std::string& name)
        {
            return placeOf(files, name) != 0;
        }

        std::string linkOf(const RequiredModList& mods, const std::string& name)
        {
            for (const RequiredMod& mod : mods)
                for (const RequiredModFile& file : mod.files)
                    if (Misc::StringUtils::ciEqual(file.name, name))
                        return mod.link;
            return std::string();
        }

        std::optional<uint32_t> loadedChecksum(const DataFileHashes& ownChecksums, const std::string& name)
        {
            for (const auto& [file, hashes] : ownChecksums)
                if (Misc::StringUtils::ciEqual(file, name) && !hashes.empty())
                    return hashes[0];
            return std::nullopt;
        }

        bool isInstalled(const Files::Collections& collections, const std::string& name)
        {
            return collections.getCollection(extensionOf(name)).doesExist(name);
        }

        // Reads the whole file, as the server's check does
        std::optional<uint32_t> installedChecksum(const Files::Collections& collections, const std::string& name)
        {
            if (!isInstalled(collections, name))
                return std::nullopt;
            const std::filesystem::path path = collections.getCollection(extensionOf(name)).getPath(name);
            if (!isLuaFile(name))
                return Utils::crc32Checksum(path.string());
            std::vector<std::string> scripts;
            return luaFileChecksum(path, collections, scripts);
        }

        // Adds a blocker when the file is absent (no checksum) or has a refused version
        bool acceptFile(Plan& plan, const std::string& name, std::optional<uint32_t> crc,
            const std::vector<uint32_t>& accepted, const std::string& link)
        {
            if (!crc)
            {
                plan.blockers.push_back({ Blocker::Kind::NotInstalled, name, link });
                return false;
            }
            if (!accepted.empty() && std::find(accepted.begin(), accepted.end(), *crc) == accepted.end())
            {
                plan.blockers.push_back({ Blocker::Kind::OtherVersion, name, link });
                return false;
            }
            return true;
        }

        struct PlanInput
        {
            const DataFileHashes& serverFiles;
            const RequiredModList& requiredMods;
            const std::vector<std::string>& own;
            const DataFileHashes& ownChecksums;
            const Files::Collections& collections;
            bool verifyNow;
        };

        bool checkDataFile(
            Plan& plan, const PlanInput& input, const std::string& name, const std::vector<uint32_t>& accepted)
        {
            std::optional<uint32_t> crc = loadedChecksum(input.ownChecksums, name);
            if (!crc && !input.verifyNow && !accepted.empty() && isInstalled(input.collections, name))
            {
                plan.toVerify.emplace_back(name, accepted);
                return true;
            }
            if (!crc)
                crc = installedChecksum(input.collections, name);
            return acceptFile(plan, name, crc, accepted, linkOf(input.requiredMods, name));
        }

        void addServerFiles(Plan& plan, const PlanInput& input)
        {
            for (const auto& [name, accepted] : input.serverFiles)
                if (checkDataFile(plan, input, name, accepted))
                    plan.content.push_back(name);
        }

        void addOwnFiles(Plan& plan, const PlanInput& input, bool luaFiles)
        {
            for (const std::string& file : input.own)
                if (isLuaFile(file) == luaFiles)
                    plan.content.push_back(file);
        }

        // The required data files the server's list does not name
        void addRequiredDataFiles(Plan& plan, const PlanInput& input)
        {
            for (const RequiredMod& mod : input.requiredMods)
                for (const RequiredModFile& file : mod.files)
                {
                    const bool inServerList = std::any_of(input.serverFiles.begin(), input.serverFiles.end(),
                        [&file](const auto& server) { return Misc::StringUtils::ciEqual(server.first, file.name); });
                    if (!inServerList && !isLuaFile(file.name) && checkDataFile(plan, input, file.name, file.hashes)
                        && !listed(plan.content, file.name))
                        plan.content.push_back(file.name);
                }
        }

        // Read at once, even without verifyNow: they are small
        void addRequiredLuaFiles(Plan& plan, const PlanInput& input)
        {
            for (const RequiredMod& mod : input.requiredMods)
                for (const RequiredModFile& file : mod.files)
                {
                    if (!isLuaFile(file.name))
                        continue;
                    const bool loaded = listed(plan.content, file.name);
                    if (loaded && file.hashes.empty())
                        continue;
                    const std::optional<uint32_t> crc = installedChecksum(input.collections, file.name);
                    if (loaded && !crc)
                        continue;
                    const std::string link = loaded ? mod.link : linkOf(input.requiredMods, file.name);
                    if (acceptFile(plan, file.name, crc, file.hashes, link) && !loaded)
                        plan.content.push_back(file.name);
                }
        }
    }

    const Blocker* Plan::blocker(const std::string& file) const
    {
        const auto found = std::find_if(blockers.begin(), blockers.end(),
            [&file](const Blocker& blocker) { return Misc::StringUtils::ciEqual(blocker.file, file); });
        return found == blockers.end() ? nullptr : &*found;
    }

    Plan plan(const DataFileHashes& serverFiles, const RequiredModList& requiredMods,
        const std::vector<std::string>& own, const DataFileHashes& ownChecksums, const Files::Collections& collections,
        bool verifyNow)
    {
        const PlanInput input{ serverFiles, requiredMods, own, ownChecksums, collections, verifyNow };
        Plan result;
        if (serverFiles.empty())
            addOwnFiles(result, input, false);
        else
            addServerFiles(result, input);
        addRequiredDataFiles(result, input);
        addOwnFiles(result, input, true); // Lua files load after the data files
        addRequiredLuaFiles(result, input);
        return result;
    }

    bool verifyNext(Plan& plan, const RequiredModList& requiredMods, const Files::Collections& collections)
    {
        if (!plan.verifying())
            return false;
        const auto& [name, accepted] = plan.toVerify[plan.verified++];
        acceptFile(plan, name, installedChecksum(collections, name), accepted, linkOf(requiredMods, name));
        return true;
    }

    std::vector<Change> changes(const Plan& plan, const std::vector<std::string>& own)
    {
        std::vector<Change> result;
        std::vector<std::size_t> loaded, ownPlaces; // the player's files still used: their index in result and place
        for (const std::string& file : plan.content)
        {
            const std::size_t place = result.size() + 1;
            const std::size_t ownPlace = placeOf(own, file);
            result.push_back({ ownPlace == 0 ? Change::Kind::Added : Change::Kind::Moved, file, place, ownPlace });
            if (ownPlace != 0)
            {
                loaded.push_back(place - 1);
                ownPlaces.push_back(ownPlace);
            }
        }
        // the fewest files count as moved, as in the refusal window
        const std::vector<bool> kept = longestIncreasing(ownPlaces);
        for (std::size_t i = 0; i < loaded.size(); ++i)
            if (kept[i])
                result[loaded[i]].kind = Change::Kind::Kept;
        for (std::size_t i = 0; i < own.size(); ++i)
            if (!listed(plan.content, own[i]))
                result.push_back({ Change::Kind::Removed, own[i], 0, i + 1 });
        return result;
    }

    namespace
    {
        constexpr const char* PASSWORD_VARIABLE = "TES3MP_RELAUNCH_PASSWORD";
        constexpr const char* PASSWORD_CHOICE_VARIABLE = "TES3MP_RELAUNCH_PASSWORD_CHOICE"; // typed: "keep" or "once"
        constexpr const char* CHARACTER_VARIABLE = "TES3MP_RELAUNCH_CHARACTER"; // "<new|known> <name>"
        constexpr const char* HASH_VARIABLE = "TES3MP_RELAUNCH_CHARACTER_HASH"; // protected (SecretStore)
        constexpr const char* HASH_ENTROPY = "tes3mp-relaunch";
        constexpr const char* ADJUSTED_VARIABLE = "TES3MP_RELAUNCH_ADJUSTED"; // "<changes> <server name>"

        std::string sAdjustedServer; // after a relaunch, until announced
        int sAdjustedChanges = -1;   // -1: no relaunch to announce

        std::string takeVariable(const char* name)
        {
            const char* value = std::getenv(name);
            if (value == nullptr)
                return std::string();
            const std::string text = value;
#ifdef _WIN32
            _putenv_s(name, "");
#else
            unsetenv(name);
#endif
            return text;
        }

        void setVariable(const char* name, const std::string& value)
        {
#ifdef _WIN32
            _putenv_s(name, value.c_str());
#else
            setenv(name, value.c_str(), 1);
#endif
        }
    }

    SignIn takeRelaunchSignIn()
    {
        const std::string adjusted = takeVariable(ADJUSTED_VARIABLE);
        const std::size_t space = adjusted.find(' ');
        if (space != std::string::npos)
        {
            sAdjustedChanges = std::atoi(adjusted.c_str());
            sAdjustedServer = adjusted.substr(space + 1);
        }
        SignIn signIn;
        signIn.serverPassword = takeVariable(PASSWORD_VARIABLE);
        const std::string choice = takeVariable(PASSWORD_CHOICE_VARIABLE);
        signIn.serverPasswordTyped = !choice.empty();
        signIn.keepServerPassword = choice == "keep";
        const std::string character = takeVariable(CHARACTER_VARIABLE);
        const std::size_t nameStart = character.find(' ');
        if (nameStart != std::string::npos)
        {
            signIn.newCharacter = character.compare(0, nameStart, "new") == 0;
            signIn.character = character.substr(nameStart + 1);
        }
        const std::string hash = takeVariable(HASH_VARIABLE);
        if (!hash.empty())
            signIn.passwordHash = SecretStore::unprotect(hash, HASH_ENTROPY);
        return signIn;
    }

    void update()
    {
        if (sAdjustedChanges < 0 || !Main::get().getLocalPlayer()->isLoggedIn())
            return;
        const std::string line
            = gui::tr("AdjustAnnounce", { { "server", sAdjustedServer }, { "changes", sAdjustedChanges } });
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Adjust: started for %s with %d changes", sAdjustedServer.c_str(),
            sAdjustedChanges);
        sAdjustedChanges = -1;
        std::string message = "#FFD27F" + line + "\n"; // colour of the game's notices
        Main::get().getGuiController()->printChatMessage(message);
    }

#ifdef _WIN32
    namespace
    {
        std::wstring widen(const std::string& text)
        {
            const int length = static_cast<int>(text.size());
            std::wstring wide(MultiByteToWideChar(CP_UTF8, 0, text.data(), length, nullptr, 0), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, text.data(), length, wide.data(), static_cast<int>(wide.size()));
            return wide;
        }

        std::string narrow(const std::wstring& text)
        {
            const int length = static_cast<int>(text.size());
            std::string utf8(WideCharToMultiByte(CP_UTF8, 0, text.data(), length, nullptr, 0, nullptr, nullptr), '\0');
            WideCharToMultiByte(
                CP_UTF8, 0, text.data(), length, utf8.data(), static_cast<int>(utf8.size()), nullptr, nullptr);
            return utf8;
        }

        // One argument, quoted by the rules of CommandLineToArgvW
        std::wstring quoted(const std::wstring& arg)
        {
            if (!arg.empty() && arg.find_first_of(L" \t\"") == std::wstring::npos)
                return arg;
            std::wstring out = L"\"";
            size_t slashes = 0;
            for (wchar_t c : arg)
            {
                if (c == L'"')
                    out.append(slashes + 1, L'\\');
                slashes = c == L'\\' ? slashes + 1 : 0;
                out += c;
            }
            out.append(slashes, L'\\');
            return out + L"\"";
        }

        std::vector<std::string> currentArguments()
        {
            int count = 0;
            LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &count);
            if (argv == nullptr)
                return {};
            std::vector<std::string> args;
            for (int i = 0; i < count; ++i)
                args.push_back(narrow(argv[i]));
            LocalFree(argv);
            return args;
        }

        bool startGame(const std::vector<std::string>& args)
        {
            std::wstring line;
            for (const std::string& arg : args)
                line += (line.empty() ? L"" : L" ") + quoted(widen(arg));
            STARTUPINFOW startup{};
            startup.cb = sizeof(startup);
            PROCESS_INFORMATION process{};
            if (!CreateProcessW(
                    nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process))
            {
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "Adjust: the game could not be started again (error %lu)",
                    GetLastError());
                return false;
            }
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Adjust: game started again (process %lu)", process.dwProcessId);
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            return true;
        }
    }
#else
    namespace
    {
        std::vector<std::string> currentArguments()
        {
            std::ifstream stream("/proc/self/cmdline", std::ios::binary);
            std::vector<std::string> args;
            for (std::string arg; std::getline(stream, arg, '\0');)
                args.push_back(arg);
            return args;
        }

        bool startGame(std::vector<std::string> args)
        {
            std::vector<char*> raw;
            for (std::string& arg : args)
                raw.push_back(arg.data());
            raw.push_back(nullptr);
            const pid_t pid = fork();
            if (pid < 0)
                return false;
            if (pid == 0)
            {
                execv("/proc/self/exe", raw.data());
                _exit(127);
            }
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Adjust: game started again (process %d)", static_cast<int>(pid));
            return true;
        }
    }
#endif

    namespace
    {
        bool startsWith(const std::string& text, const std::string& prefix)
        {
            return text.rfind(prefix, 0) == 0;
        }

        // The arguments of this game without its content, server and, when another one is given, password
        std::vector<std::string> keptArguments(bool otherPassword)
        {
            const std::vector<std::string> args = currentArguments();
            std::vector<std::string> kept;
            for (std::size_t i = 0; i < args.size(); ++i)
            {
                const std::string& arg = args[i];
                if (i > 0 && (arg == "--content" || arg == "--connect"))
                    ++i; // its value is the next argument
                else if (i == 0
                    || !(startsWith(arg, "--content=") || startsWith(arg, "--connect=") || arg == "--replace=content"
                        || (otherPassword && startsWith(arg, "--password="))))
                    kept.push_back(arg);
            }
            return kept;
        }
    }

    bool relaunch(const std::vector<std::string>& content, const std::string& address, const SignIn& signIn,
        const std::string& server, int changes)
    {
        std::vector<std::string> args = keptArguments(!signIn.serverPassword.empty());
        if (args.empty())
            return false;
        args.push_back("--replace=content");
        for (const std::string& file : content)
            args.push_back("--content=" + file);
        args.push_back("--connect=" + address);
        setVariable(PASSWORD_VARIABLE, signIn.serverPassword);
        setVariable(PASSWORD_CHOICE_VARIABLE,
            signIn.serverPasswordTyped ? (signIn.keepServerPassword ? "keep" : "once") : "");
        setVariable(CHARACTER_VARIABLE,
            signIn.character.empty() ? "" : (signIn.newCharacter ? "new " : "known ") + signIn.character);
        setVariable(HASH_VARIABLE,
            signIn.passwordHash.empty() ? "" : SecretStore::protect(signIn.passwordHash, HASH_ENTROPY));
        setVariable(ADJUSTED_VARIABLE, std::to_string(changes) + " " + server);
        const bool started = startGame(args);
        // The new game has its own copy: nothing else started from this one gets the passwords
        for (const char* name : { PASSWORD_VARIABLE, PASSWORD_CHOICE_VARIABLE, CHARACTER_VARIABLE, HASH_VARIABLE,
                 ADJUSTED_VARIABLE })
            takeVariable(name);
        return started;
    }
}
