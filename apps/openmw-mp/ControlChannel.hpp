#ifndef OPENMW_CONTROLCHANNEL_HPP
#define OPENMW_CONTROLCHANNEL_HPP

#include <filesystem>
#include <memory>
#include <string>

#include <components/openmw-mp/Control/ControlServer.hpp>

namespace mwmp
{
    // The commands that the host's tools may send to this server. They are a closed list, the server's own and those of its
    // scripts (OnControlCommand): none runs code sent by the client, reads or writes a file it names, or reaches the
    // system.
    class ControlChannel
    {
    public:
        // Null if it is disabled or cannot be opened: the server runs without it. The folder gets the access file.
        static std::unique_ptr<ControlChannel> open(const std::filesystem::path &folder, unsigned short gamePort,
            const std::filesystem::path &home);

        ControlChannel(const std::filesystem::path &folder, unsigned short port, const std::filesystem::path &home);
        ~ControlChannel();

        void poll();
        // Answer of the scripts to the command being handled: a JSON result, or the text of an error
        void answer(bool succeeded, const std::string &text);
        // JSON object of an event
        void sendEvent(const std::string &line);

    private:
        std::string handle(const control::Request &request);
        std::string callScripts(const control::Request &request);
        std::string copyData();

        std::filesystem::path accessFile;
        std::filesystem::path home;
        std::unique_ptr<control::ControlServer> server;
        // Exceptions in flight when the channel was opened: one more at its end is a crash, not a stop
        int exceptions;

        bool answered = false;
        bool scriptSucceeded = false;
        std::string scriptAnswer;
    };
}

#endif
