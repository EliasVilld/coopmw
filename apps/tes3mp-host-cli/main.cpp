#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#endif
#include <boost/asio.hpp>

#include <boost/program_options.hpp>
#include <boost/property_tree/json_parser.hpp>
#include <boost/property_tree/ptree.hpp>

#include <components/files/configurationmanager.hpp>
#include <components/openmw-mp/Control/ControlProtocol.hpp>

#include "runserver.hpp"

#include <chrono>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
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
        { "players", {}, 0, "list the players in the game" },
        { "accounts", {}, 0, "list the accounts of the server" },
        { "say", { "text" }, 1, "send a message to the players" },
        { "kick", { "account" }, 1, "disconnect a player" },
        { "ban", { "account" }, 1, "ban an account and the IP addresses it used" },
        { "unban", { "account" }, 1, "cancel the ban of an account" },
        { "banip", { "ip" }, 1, "ban an IP address" },
        { "unbanip", { "ip" }, 1, "cancel the ban of an IP address" },
        { "banlist", {}, 0, "list what is banned" },
        { "setrank", { "account", "rank" }, 2, "make an account a player, moderator, admin or owner" },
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

        Tree call(const std::string& line)
        {
            mStream << line << std::endl;
            mStream.expires_after(answerTime);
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
                if (message.get("event", "") == name)
                    return true;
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

    void printUsage(const bpo::options_description& options)
    {
        std::cout << "Usage: tes3mp-host-cli [options] <command> [arguments]\n"
                     "       tes3mp-host-cli run [options of the server]\n"
                     "Controls the server running on this computer, given the same --config as the server.\n\n"
                     "Commands:\n"
                     "  run\n      start the server, and start it again when it is asked to restart\n";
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
    // The arguments are in the code page of the system
    std::string toUtf8(const std::string& text)
    {
        std::wstring wide(MultiByteToWideChar(CP_ACP, 0, text.data(), static_cast<int>(text.size()), nullptr, 0), L' ');
        MultiByteToWideChar(CP_ACP, 0, text.data(), static_cast<int>(text.size()), wide.data(), static_cast<int>(wide.size()));
        const int wideSize = static_cast<int>(wide.size());
        std::string result(WideCharToMultiByte(CP_UTF8, 0, wide.data(), wideSize, nullptr, 0, nullptr, nullptr), ' ');
        WideCharToMultiByte(
            CP_UTF8, 0, wide.data(), wideSize, result.data(), static_cast<int>(result.size()), nullptr, nullptr);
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
    std::string toUtf8(const std::string& text)
    {
        return text;
    }

    struct ConsoleCodePage
    {
    };
#endif
}

int main(int argc, char* argv[])
{
    if (argc > 1 && std::string(argv[1]) == "run")
        return host::runServer(argc, argv);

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
        bpo::store(bpo::command_line_parser(argc, argv).options(all).positional(positional).run(), variables);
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
            request.arguments[command->arguments[i - 1]] = toUtf8(words[i]);

        Files::ConfigurationManager configuration(true);
        configuration.processPaths(variables, std::filesystem::current_path());
        configuration.readConfiguration(variables, all, true);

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
