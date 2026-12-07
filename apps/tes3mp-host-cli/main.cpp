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

#include <chrono>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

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

    constexpr std::chrono::seconds answerTime(5);
    constexpr std::chrono::seconds stopTime(60);

    class Client
    {
    public:
        explicit Client(const control::Access& access)
        {
            mStream.expires_after(answerTime);
            mStream.connect(boost::asio::ip::tcp::endpoint(boost::asio::ip::address_v4::loopback(), access.port));
        }

        bool isConnected() const { return static_cast<bool>(mStream); }

        void send(const std::string& line) { mStream << line << std::endl; }

        bool receive(Tree& message, std::chrono::seconds time)
        {
            mStream.expires_after(time);
            std::string line;
            if (!std::getline(mStream, line))
                return false;
            std::istringstream stream(line);
            boost::property_tree::read_json(stream, message);
            return true;
        }

        Tree call(const std::string& line)
        {
            send(line);
            Tree answer;
            if (!receive(answer, answerTime))
                throw std::runtime_error("no answer from the server");
            if (!answer.get("ok", false))
                throw std::runtime_error(answer.get("error", "refused"));
            return answer;
        }

    private:
        boost::asio::ip::tcp::iostream mStream;
    };

    int run(const std::string& command, const control::Access& access)
    {
        Client client(access);
        if (!client.isConnected())
        {
            std::cerr << "No server is running." << std::endl;
            return NoServer;
        }

        client.call(control::makeTokenLine(access.token));
        const Tree answer = client.call("{\"id\": 1, \"cmd\": " + control::quote(command) + "}");

        if (command != "stop")
        {
            if (const auto result = answer.get_child_optional("result"))
                for (const auto& [key, value] : *result)
                    if (value.empty())
                        std::cout << key << ": " << value.data() << '\n';
            return Success;
        }

        std::cout << "Stopping the server..." << std::endl;
        Tree event;
        if (!client.receive(event, stopTime) || event.get("event", "") != "stopped")
            throw std::runtime_error("the server didn't say that everything is saved, see its log");
        std::cout << "Everything is saved." << std::endl;
        return Success;
    }
}

int main(int argc, char* argv[])
{
    try
    {
        bpo::options_description options("Options");
        options.add_options()("help", "print this help");
        // The same folders as the server's
        Files::ConfigurationManager::addCommonOptions(options);
        bpo::options_description all;
        all.add(options).add_options()("command", bpo::value<std::string>()->default_value(""));

        bpo::positional_options_description positional;
        positional.add("command", 1);

        bpo::variables_map variables;
        bpo::store(bpo::command_line_parser(argc, argv).options(all).positional(positional).run(), variables);
        bpo::notify(variables);

        const std::string command = variables["command"].as<std::string>();
        if (variables.count("help") || (command != "status" && command != "stop"))
        {
            std::cout << "Usage: tes3mp-host-cli [options] <command>\n"
                         "Controls the server running on this computer, given the same --config as the server.\n\n"
                         "Commands:\n"
                         "  status  print the state of the server\n"
                         "  stop    save everything, then stop the server\n\n"
                      << options;
            return variables.count("help") ? Success : WrongUsage;
        }

        Files::ConfigurationManager configuration(true);
        configuration.processPaths(variables, std::filesystem::current_path());
        configuration.readConfiguration(variables, all, true);

        const auto access = control::readAccess(control::getAccessFile(configuration.getUserConfigPath()));
        if (!access)
        {
            std::cerr << "No server is running with this configuration." << std::endl;
            return NoServer;
        }
        return run(command, *access);
    }
    catch (const std::exception& e)
    {
        std::cerr << "Error: " << e.what() << std::endl;
        return Failure;
    }
}
