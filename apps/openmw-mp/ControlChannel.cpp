#include "ControlChannel.hpp"

#include <chrono>
#include <exception>
#include <stdexcept>

#include <components/files/conversion.hpp>
#include <components/openmw-mp/Control/Backup.hpp>
#include <components/openmw-mp/Control/ControlProtocol.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/Version.hpp>
#include <components/settings/settings.hpp>

#include <Script/Script.hpp>

#include "Networking.hpp"
#include "Player.hpp"

using namespace mwmp;

namespace
{
    const std::chrono::steady_clock::time_point startTime = std::chrono::steady_clock::now();

    std::string describeServer()
    {
        const Networking &networking = Networking::get();
        const auto uptime = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - startTime);
        return "{\"hostname\": " + control::quote(Settings::Manager::getString("hostname", "General"))
            + ", \"version\": " + control::quote(TES3MP_VERSION)
            + ", \"protocol\": " + std::to_string(TES3MP_PROTO_VERSION)
            + ", \"port\": " + std::to_string(networking.getPort())
            + ", \"players\": " + std::to_string(Players::getPlayers()->size())
            + ", \"maximumPlayers\": " + std::to_string(networking.maxConnections())
            + ", \"uptime\": " + std::to_string(uptime.count()) + "}";
    }
}

std::unique_ptr<ControlChannel> ControlChannel::open(const std::filesystem::path &folder, unsigned short gamePort,
    const std::filesystem::path &home)
{
    try
    {
        if (!Settings::Manager::getBool("enabled", "Control"))
            return nullptr;
        const int port = Settings::Manager::getInt("port", "Control");
        if (port < 0 || port > 65535)
            throw std::runtime_error("invalid port");
        return std::make_unique<ControlChannel>(folder,
            port == 0 ? control::getDefaultPort(gamePort) : static_cast<unsigned short>(port), home);
    }
    catch (const std::exception &e)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "No control channel: %s", e.what());
        return nullptr;
    }
}

ControlChannel::ControlChannel(const std::filesystem::path &folder, unsigned short port,
    const std::filesystem::path &home)
    : accessFile(control::getAccessFile(folder))
    , home(std::filesystem::absolute(home))
    , exceptions(std::uncaught_exceptions())
{
    const std::string token = control::makeToken();
    server = std::make_unique<control::ControlServer>(port, token,
        [this](const control::Request &request) { return handle(request); },
        [](const std::string &message) { LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "%s", message.c_str()); });
    // Only once the port is ours: the token is never given to another program listening on it
    std::filesystem::create_directories(folder);
    control::writeAccess(accessFile, { server->getPort(), token });
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Control channel open on 127.0.0.1:%i", server->getPort());
}

ControlChannel::~ControlChannel()
{
    if (std::uncaught_exceptions() == exceptions)
        server->announceStopped();
    std::error_code ignored;
    std::filesystem::remove(accessFile, ignored);
}

void ControlChannel::poll()
{
    server->poll();
}

void ControlChannel::answer(bool succeeded, const std::string &text)
{
    answered = true;
    scriptSucceeded = succeeded;
    scriptAnswer = text;
}

void ControlChannel::sendEvent(const std::string &line)
{
    // A line end would start another message
    if (line.find_first_of("\r\n") == std::string::npos)
        server->sendEvent(line);
}

std::string ControlChannel::handle(const control::Request &request)
{
    const std::string &command = request.command;
    if (command == "hello")
        return "{\"protocol\": " + std::to_string(control::protocolVersion)
            + ", \"version\": " + control::quote(TES3MP_VERSION) + ", \"commands\": [\"hello\", \"status\", \"stop\", \"backup\"]}";
    if (command == "status")
        return describeServer();
    if (command == "stop")
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Stopping the server, asked by the control channel");
        Networking::getPtr()->stopServer(0);
        return "null";
    }
    if (command == "backup")
        return copyData();
    return callScripts(request);
}

// The scripts and the network wait meanwhile, so that nothing changes: the rest of the backup is left to the tool
std::string ControlChannel::copyData()
{
    const auto start = std::chrono::steady_clock::now();
    // What could not be saved is as it was in the files: better than no backup at all, and the tool tells the host
    std::string problem;
    try
    {
        callScripts({ 0, "save", {} });
    }
    catch (const std::exception &e)
    {
        problem = e.what();
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Backup without everything: %s", e.what());
    }
    const std::string name = control::copyData(home, control::BackupKind::Manual);
    const auto time = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Data saved and copied for the backup %s in %i ms", name.c_str(),
        static_cast<int>(time.count()));
    return "{\"name\": " + control::quote(name) + ", \"home\": " + control::quote(Files::pathToUnicodeString(home))
        + (problem.empty() ? "" : ", \"problem\": " + control::quote(problem)) + "}";
}

std::string ControlChannel::callScripts(const control::Request &request)
{
    answered = false;
    Script::Call<Script::CallbackIdentity("OnControlCommand")>(request.command.c_str(),
        control::makeObject(request.arguments).c_str());
    if (!answered)
        throw std::runtime_error("the command failed, see the log of the server");
    if (!scriptSucceeded)
        throw std::runtime_error(scriptAnswer);
    if (scriptAnswer.find_first_of("\r\n") != std::string::npos)
        throw std::runtime_error("invalid answer of the scripts");
    return scriptAnswer;
}
