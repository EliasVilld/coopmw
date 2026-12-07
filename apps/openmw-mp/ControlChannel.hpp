#ifndef OPENMW_CONTROLCHANNEL_HPP
#define OPENMW_CONTROLCHANNEL_HPP

#include <filesystem>
#include <memory>
#include <string>

#include <components/openmw-mp/Control/ControlServer.hpp>

namespace mwmp
{
    // The commands that the host's tools may send to this server. They are a closed list: none runs a script, reads or
    // writes a file named by the client, or reaches the system.
    class ControlChannel
    {
    public:
        // Null if it is disabled or cannot be opened: the server runs without it. The folder gets the access file.
        static std::unique_ptr<ControlChannel> open(const std::filesystem::path &folder, unsigned short gamePort);

        ControlChannel(const std::filesystem::path &folder, unsigned short port);
        ~ControlChannel();

        void poll();

    private:
        std::string handle(const std::string &command);

        std::filesystem::path accessFile;
        std::unique_ptr<control::ControlServer> server;
        // Exceptions in flight when the channel was opened: one more at its end is a crash, not a stop
        int exceptions;
    };
}

#endif
