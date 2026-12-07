#ifndef OPENMW_CONTROLSERVER_HPP
#define OPENMW_CONTROLSERVER_HPP

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "ControlProtocol.hpp"

namespace mwmp::control
{
    // Server side of the control channel (ControlProtocol.hpp). It only ever listens on 127.0.0.1, and has no thread:
    // requests are read and handled in poll(), which never waits.
    class ControlServer
    {
    public:
        // JSON result of a command, or an exception whose text is the error given to the client
        using Handler = std::function<std::string(const Request& request)>;
        using Logger = std::function<void(const std::string& message)>;

        // Port 0: any free one. Throws if the port is taken.
        ControlServer(std::uint16_t port, std::string token, Handler handler, Logger logger);
        ~ControlServer();

        std::uint16_t getPort() const;
        void poll();
        // Sends an event (ControlProtocol.hpp) to the signed in clients
        void sendEvent(const std::string& line);
        // From now on, requests are refused: the handler is no longer called
        void close();
        // Closes, and tells the signed in clients that the server has saved everything
        void announceStopped();

    private:
        struct Impl;
        std::shared_ptr<Impl> mImpl;
    };
}

#endif
