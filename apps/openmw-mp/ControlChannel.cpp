#include "ControlChannel.hpp"

#include <chrono>
#include <exception>
#include <stdexcept>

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

std::unique_ptr<ControlChannel> ControlChannel::open(const std::filesystem::path &folder, unsigned short gamePort)
{
    try
    {
        if (!Settings::Manager::getBool("enabled", "Control"))
            return nullptr;
        const int port = Settings::Manager::getInt("port", "Control");
        if (port < 0 || port > 65535)
            throw std::runtime_error("invalid port");
        return std::make_unique<ControlChannel>(folder,
            port == 0 ? control::getDefaultPort(gamePort) : static_cast<unsigned short>(port));
    }
    catch (const std::exception &e)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "No control channel: %s", e.what());
        return nullptr;
    }
}

ControlChannel::ControlChannel(const std::filesystem::path &folder, unsigned short port)
    : accessFile(control::getAccessFile(folder))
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
            + ", \"version\": " + control::quote(TES3MP_VERSION) + ", \"commands\": [\"hello\", \"status\", \"stop\"]}";
    if (command == "status")
        return describeServer();
    if (command == "stop")
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Stopping the server, asked by the control channel");
        Networking::getPtr()->stopServer(0);
        return "null";
    }

    answered = false;
    Script::Call<Script::CallbackIdentity("OnControlCommand")>(command.c_str(),
        control::makeObject(request.arguments).c_str());
    if (!answered)
        throw std::runtime_error("the command failed, see the log of the server");
    if (!scriptSucceeded)
        throw std::runtime_error(scriptAnswer);
    if (scriptAnswer.find_first_of("\r\n") != std::string::npos)
        throw std::runtime_error("invalid answer of the scripts");
    return scriptAnswer;
}
