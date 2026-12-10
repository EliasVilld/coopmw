#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#endif
#include <utility> // Boost 1.74's asio uses std::exchange without including it
#include <boost/asio.hpp>

#include <boost/program_options.hpp>
#include <boost/property_tree/json_parser.hpp>
#include <boost/property_tree/ptree.hpp>

#include <components/debug/debuglog.hpp>
#include <components/files/configurationmanager.hpp>
#include <components/files/conversion.hpp>
#include <components/openmw-mp/Control/Backup.hpp>
#include <components/openmw-mp/Control/ControlProtocol.hpp>
#include <components/openmw-mp/Version.hpp>

#include "local.hpp"
#include "runserver.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#include <windows.h>

#include <shellapi.h>
#endif

namespace
{
    namespace bpo = boost::program_options;
    namespace control = mwmp::control;
    using Tree = boost::property_tree::ptree;

    enum ExitCode
    {
        Success = 0,
        Failure = 1, // the server refused, or ended without saying that everything is saved
        NoServer = 2,
        WrongUsage = 3,
    };

    constexpr std::chrono::seconds answerTime(10);
    constexpr std::chrono::seconds stopTime(60);
    constexpr std::chrono::seconds backupTime(120);
    constexpr std::size_t keptStartBackups = 5;
    constexpr std::size_t keptRestoreBackups = 10;

    struct Command
    {
        std::string name;
        std::vector<std::string> arguments;
        std::size_t required; // of the arguments
        std::string help;
    };

    const std::vector<Command> commands{
        { "status", {}, 0, "print the state of the server" },
        { "stop", {}, 0, "save everything and stop the server, at once" },
        { "shutdown", { "delay" }, 0, "the same after a delay in seconds (60 by default), which the players are told" },
        { "restart", { "delay" }, 0, "the same, then start the server again (if it was started by run)" },
        { "cancel", {}, 0, "cancel a shutdown or a restart" },
        { "save", {}, 0, "save everything while the game goes on" },
        { "backup", { "kept" }, 0, "back up the world, and delete the oldest backups beyond this number (10 by default)" },
        { "backups", {}, 0, "list the backups" },
        { "restore", { "backup" }, 1, "put a backup in place of the world, itself backed up first (the server stopped)" },
        { "logs", { "lines" }, 0, "print the last lines of the log of the server (40 by default)" },
        { "purgelogs", { "days" }, 0, "delete the logs of the server older than this (30 days by default)" },
        { "players", {}, 0, "list the players in the game" },
        { "accounts", {}, 0, "list the accounts of the server" },
        { "say", { "text" }, 1, "send a message to the players" },
        { "kick", { "account" }, 1, "disconnect a player" },
        { "ban", { "account" }, 1, "ban an account (its IP addresses stay allowed: see banip)" },
        { "unban", { "account" }, 1, "cancel the ban of an account" },
        { "banip", { "ip" }, 1, "ban an IP address" },
        { "unbanip", { "ip" }, 1, "cancel the ban of an IP address" },
        { "banlist", {}, 0, "list what is banned" },
        { "allow", { "account" }, 1, "add an account to the allow list (used when useAllowList is true)" },
        { "disallow", { "account" }, 1, "remove an account from the allow list" },
        { "allowlist", {}, 0, "list the accounts of the allow list" },
        { "setrank", { "account", "rank" }, 2, "make an account a player, moderator, admin or owner (kept in ranks.json)" },
        { "ranks", {}, 0, "list the ranks declared in ranks.json" },
        { "resetpassword", { "account" }, 1, "end the password of a player, and get a code for them to choose another" },
        { "settings", { "group" }, 0, "list the settings of the server, or of a group" },
        { "set", { "key", "value" }, 2, "change a setting" },
        { "unset", { "key" }, 1, "give a setting its default value again" },
    };

    class Client
    {
    public:
        explicit Client(const control::Access& access)
        {
            mStream.expires_after(answerTime);
            mStream.connect(boost::asio::ip::tcp::endpoint(boost::asio::ip::address_v4::loopback(), access.port));
        }

        bool isConnected() const { return static_cast<bool>(mStream); }

        Tree call(const std::string& line, std::chrono::seconds time = answerTime)
        {
            mStream << line << std::endl;
            mStream.expires_after(time);
            Tree answer;
            do
            {
                if (!receive(answer))
                    throw std::runtime_error("no answer from the server");
            } while (answer.count("event") != 0);
            if (!answer.get("ok", false))
                throw std::runtime_error(answer.get("error", "refused"));
            return answer;
        }

        bool waitForEvent(const std::string& name, std::chrono::seconds time)
        {
            mStream.expires_after(time);
            Tree message;
            while (receive(message))
            {
                const std::string event = message.get("event", "");
                if (event == "saveFailed")
                    throw std::runtime_error("the server could not save everything, see its log");
                if (event == name)
                    return true;
            }
            return false;
        }

    private:
        bool receive(Tree& message)
        {
            std::string line;
            if (!std::getline(mStream, line))
                return false;
            std::istringstream stream(line);
            message.clear();
            boost::property_tree::read_json(stream, message);
            return true;
        }

        boost::asio::ip::tcp::iostream mStream;
    };

    // A text given by the server, without what could control the terminal
    std::string clean(std::string text)
    {
        for (char& c : text)
            if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F)
                c = ' ';
        return text;
    }

    void print(const Tree& result)
    {
        for (const auto& [key, value] : result)
        {
            if (value.empty())
                std::cout << (key.empty() ? "" : key + ": ") << clean(value.data()) << '\n';
            else if (key.empty())
            {
                // One line for each object of a list, starting with the account
                std::cout << clean(value.get("account", ""));
                for (const auto& [name, field] : value)
                    if (name != "account")
                        std::cout << ", " << name << ": " << clean(field.data());
                std::cout << '\n';
            }
            else
            {
                std::cout << key << ":\n";
                print(value);
            }
        }
    }

    void printSettings(const Tree& settings, const std::string& group)
    {
        std::string current;
        for (const auto& [index, setting] : settings)
        {
            const std::string name = setting.get("group", "");
            if (!group.empty() && name != group)
                continue;
            if (name != current)
                std::cout << '[' << clean(name) << "]\n";
            current = name;

            const std::string value = setting.get("value", "");
            std::cout << "  " << clean(setting.get("key", "")) << " = " << clean(value);
            if (const auto next = setting.get_optional<std::string>("next"))
                std::cout << ", " << clean(*next) << " at the next start";
            std::cout << "  (";
            if (const auto values = setting.get_child_optional("values"))
            {
                std::string separator;
                for (const auto& [i, allowed] : *values)
                {
                    std::cout << separator << clean(allowed.data());
                    separator = "|";
                }
            }
            else if (const auto min = setting.get_optional<std::string>("min"))
                std::cout << clean(*min) << " to " << clean(setting.get("max", ""));
            else
                std::cout << "true|false";
            if (value != setting.get("default", ""))
                std::cout << ", default " << clean(setting.get("default", ""));
            if (!setting.get("live", false))
                std::cout << ", changes at the next start";
            std::cout << ")\n      " << clean(setting.get("help", "")) << '\n';
        }
        if (current.empty())
            std::cout << "None.\n";
    }

    int run(const control::Request& request, const control::Access& access)
    {
        Client client(access);
        if (!client.isConnected())
        {
            std::cerr << "No server is running." << std::endl;
            return NoServer;
        }

        client.call(control::makeTokenLine(access.token));
        const Tree answer = client.call(control::makeRequest(request));

        if (request.command == "stop")
        {
            std::cout << "Stopping the server..." << std::endl;
            if (!client.waitForEvent("stopped", stopTime))
                throw std::runtime_error("the server didn't say that everything is saved, see its log");
            std::cout << "Everything is saved." << std::endl;
            return Success;
        }

        const auto result = answer.get_child_optional("result");
        if (request.command == "resetpassword" && result)
            std::cout << "Code of " << clean(request.arguments.at("account")) << ": " << clean(result->get("code", ""))
                      << "\nIt is shown only once. The player has " << result->get("minutes", "")
                      << " minutes to sign in with it as their password, and then chooses a new one.\n"
                         "The previous password no longer works.\n";
        else if (request.command == "settings" && result)
        {
            const auto group = request.arguments.find("group");
            printSettings(*result, group == request.arguments.end() ? std::string() : group->second);
        }
        else if ((request.command == "set" || request.command == "unset") && result)
            std::cout << clean(request.arguments.at("key")) << " = " << clean(result->get("value", ""))
                      << (result->get("live", false) ? "\n" : ", at the next start of the server\n");
        else if (result && !result->empty())
            print(*result);
        else
            std::cout << (result && result->data() == "null" ? "Done.\n" : "None.\n");
        return Success;
    }

    int backUp(const std::filesystem::path& home, const std::optional<control::Access>& access, std::size_t kept)
    {
        std::filesystem::path place = home;
        std::string name;
        std::string problem;

        std::unique_ptr<Client> client;
        if (access)
            client = std::make_unique<Client>(*access);
        if (client && client->isConnected())
        {
            client->call(control::makeTokenLine(access->token));
            const Tree answer = client->call(control::makeRequest({ 1, "backup", {} }), backupTime);
            name = answer.get<std::string>("result.name");
            place = Files::pathFromUnicodeString(answer.get<std::string>("result.home"));
            problem = answer.get("result.problem", "");
            control::finishBackup(place, name);
        }
        else
            name = host::backUpStopped(place, control::BackupKind::Manual);

        std::cout << "Backup " << name << " made." << std::endl;
        if (!problem.empty())
        {
            // The older ones may be the only ones that hold everything
            std::cerr << "It may lack the last changes: " << clean(problem) << ". No old backup is deleted." << std::endl;
            return Failure;
        }
        if (const std::size_t count = control::pruneBackups(place, control::BackupKind::Manual, kept))
            std::cout << "Old backups deleted: " << count << '.' << std::endl;
        return Success;
    }

    std::size_t getNumber(const control::Request& request, const std::string& name, std::size_t standard)
    {
        const auto found = request.arguments.find(name);
        if (found == request.arguments.end())
            return standard;
        const std::string& text = found->second;
        if (text.empty() || text.size() > 6 || text.find_first_not_of("0123456789") != std::string::npos
            || std::stoul(text) == 0)
            throw std::runtime_error("\"" + text + "\" is not a number");
        return std::stoul(text);
    }

    // The commands that don't need the server to run
    std::optional<int> runLocal(const control::Request& request, const Files::ConfigurationManager& configuration)
    {
        if (request.command == "logs")
            return host::printLog(configuration.getLogPath(), getNumber(request, "lines", 40)) ? Success : Failure;
        if (request.command == "purgelogs")
        {
            std::cout << "Logs deleted: " << host::purgeLogs(configuration.getLogPath(), getNumber(request, "days", 30))
                      << ".\n";
            return Success;
        }
        if (request.command == "backup")
            return backUp(host::findHome(configuration),
                control::readAccess(control::getAccessFile(configuration.getUserConfigPath())),
                getNumber(request, "kept", 10));
        if (request.command == "backups")
        {
            const auto backups = control::listBackups(host::findHome(configuration));
            for (const control::BackupInfo& info : backups)
                std::cout << info.name << ", files: " << info.files << ", size: " << info.size / 1024 << " KB\n";
            if (backups.empty())
                std::cout << "None.\n";
            return Success;
        }
        if (request.command == "restore")
        {
            const std::string saved = host::restoreStopped(host::findHome(configuration), request.arguments.at("backup"));
            std::cout << "Backup " << request.arguments.at("backup") << " restored.\n";
            control::pruneBackups(host::findHome(configuration), control::BackupKind::Restore, keptRestoreBackups);
            if (!saved.empty())
                std::cout << "What it replaces is in the backup " << saved << ".\n";
            return Success;
        }
        return std::nullopt;
    }

    // Before each start by run: never prevents it
    void backUpBeforeStart(const std::filesystem::path& home)
    {
        try
        {
            if (!std::filesystem::exists(control::getDataFolder(home)) && !control::recoverData(home))
                return;
            host::backUpStopped(home, control::BackupKind::Start);
            control::pruneBackups(home, control::BackupKind::Start, keptStartBackups);
        }
        catch (const std::exception& e)
        {
            std::cerr << "The world was not backed up before the start: " << e.what() << std::endl;
        }
    }

    int runServer(int argc, char* argv[])
    {
        std::filesystem::path home;
        try
        {
            bpo::options_description options;
            Files::ConfigurationManager::addCommonOptions(options);
            bpo::variables_map variables;
            bpo::store(bpo::command_line_parser(argc - 1, argv + 1).options(options).allow_unregistered().run(), variables);
            bpo::notify(variables);
            Files::ConfigurationManager configuration(true);
            configuration.processPaths(variables, std::filesystem::current_path());
            configuration.readConfiguration(variables, options, true);
            home = host::findHome(configuration);
        }
        catch (const std::exception& e)
        {
            std::cerr << "No backups before the start: " << e.what() << std::endl;
        }
        return host::runServer(argc, argv, [home] {
            if (!home.empty())
                backUpBeforeStart(home);
        });
    }

    // The options first, then "--" and the command: a word of the command that starts with "-" (a negative value) is
    // one of its arguments. An option written after the command ("--name value" or "--name=value") is still one
    std::vector<std::string> commandLast(const std::vector<std::string>& arguments)
    {
        const auto isCommand = [](const std::string& word) {
            return std::any_of(commands.begin(), commands.end(), [&](const Command& known) { return word == known.name; });
        };
        std::vector<std::string> options;
        std::vector<std::string> words;
        bool command = false;
        for (std::size_t i = 0; i < arguments.size(); ++i)
        {
            const std::string& word = arguments[i];
            if (word == "--")
                command = true;
            else if (word.size() > 2 && word.compare(0, 2, "--") == 0)
            {
                options.push_back(word);
                if (word.find('=') == std::string::npos && word != "--help" && i + 1 < arguments.size())
                    options.push_back(arguments[++i]);
            }
            else if (command || isCommand(word))
            {
                command = true;
                words.push_back(word);
            }
            else
                options.push_back(word);
        }
        options.push_back("--");
        options.insert(options.end(), words.begin(), words.end());
        return options;
    }

    void printUsage(const bpo::options_description& options)
    {
        std::cout << "Usage: tes3mp-host-cli [options] <command> [arguments]\n"
                     "       tes3mp-host-cli run [options of the server]\n"
                     "Controls the " COOPMW_NAME " server of this computer, given the same --config as the server and run from the"
                     " same folder.\n\n"
                     "Commands:\n"
                     "  run\n      back up the world and start the server, again each time it is asked to restart\n";
        for (const Command& command : commands)
        {
            std::cout << "  " << command.name;
            for (std::size_t i = 0; i < command.arguments.size(); ++i)
                std::cout << (i < command.required ? " <" : " [") << command.arguments[i]
                          << (i < command.required ? ">" : "]");
            std::cout << "\n      " << command.help << '\n';
        }
        std::cout << '\n' << options;
    }

#ifdef _WIN32
    // In UTF-8: the ones given to main lose the characters the code page of the system does not have
    std::vector<std::string> getArguments(int, char**)
    {
        int count = 0;
        wchar_t** const words = CommandLineToArgvW(GetCommandLineW(), &count);
        std::vector<std::string> result;
        for (int i = 1; i < count; ++i)
        {
            const std::wstring_view word = words[i];
            const int wideSize = static_cast<int>(word.size());
            std::string text(WideCharToMultiByte(CP_UTF8, 0, word.data(), wideSize, nullptr, 0, nullptr, nullptr), ' ');
            WideCharToMultiByte(
                CP_UTF8, 0, word.data(), wideSize, text.data(), static_cast<int>(text.size()), nullptr, nullptr);
            result.push_back(std::move(text));
        }
        LocalFree(words);
        return result;
    }

    // The console prints UTF-8 while this program runs
    struct ConsoleCodePage
    {
        const UINT mPrevious = GetConsoleOutputCP();

        ConsoleCodePage() { SetConsoleOutputCP(CP_UTF8); }
        ~ConsoleCodePage() { SetConsoleOutputCP(mPrevious); }
    };
#else
    std::vector<std::string> getArguments(int argc, char* argv[])
    {
        return std::vector<std::string>(argv + 1, argv + argc);
    }

    struct ConsoleCodePage
    {
    };
#endif
}

int main(int argc, char* argv[])
{
    // Not the files it reads
    Log::sMinDebugLevel = Debug::Warning;

    if (argc > 1 && std::string(argv[1]) == "run")
        return runServer(argc, argv);

    [[maybe_unused]] const ConsoleCodePage codePage;
    try
    {
        bpo::options_description options("Options");
        options.add_options()("help", "print this help");
        // The same folders as the server's
        Files::ConfigurationManager::addCommonOptions(options);
        bpo::options_description all;
        all.add(options).add_options()("command", bpo::value<std::vector<std::string>>()->default_value({}, ""));

        bpo::positional_options_description positional;
        positional.add("command", -1);

        bpo::variables_map variables;
        bpo::store(bpo::command_line_parser(commandLast(getArguments(argc, argv))).options(all).positional(positional).run(),
            variables);
        bpo::notify(variables);

        const std::vector<std::string> words = variables["command"].as<std::vector<std::string>>();
        const Command* command = nullptr;
        for (const Command& known : commands)
            if (!words.empty() && words[0] == known.name)
                command = &known;
        if (variables.count("help") || command == nullptr || words.size() - 1 < command->required
            || words.size() - 1 > command->arguments.size())
        {
            printUsage(options);
            return variables.count("help") ? Success : WrongUsage;
        }

        control::Request request{ 1, command->name, {} };
        for (std::size_t i = 1; i < words.size(); ++i)
            request.arguments[command->arguments[i - 1]] = words[i];

        Files::ConfigurationManager configuration(true);
        configuration.processPaths(variables, std::filesystem::current_path());
        configuration.readConfiguration(variables, all, true);

        if (const auto code = runLocal(request, configuration))
            return *code;

        const auto access = control::readAccess(control::getAccessFile(configuration.getUserConfigPath()));
        if (!access)
        {
            std::cerr << "No server is running with this configuration." << std::endl;
            return NoServer;
        }
        return run(request, *access);
    }
    catch (const std::exception& e)
    {
        std::cerr << "Error: " << e.what() << std::endl;
        return Failure;
    }
}
