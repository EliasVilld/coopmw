#ifndef OPENMW_MWMP_COOPCHANNEL_HPP
#define OPENMW_MWMP_COOPCHANNEL_HPP

#include <functional>
#include <string>

#include <components/openmw-mp/Base/BasePlayer.hpp>

namespace mwmp
{
    // P28, batch (c): generic channel between the client and the server scripts. T108c (protocol 13): carried by its
    // own packet ID_COOP_CHANNEL (PacketCoopChannel: channel, sender, payload, each bounded):
    // - client -> server: channel and payload (server script event OnCoopChannel);
    // - server -> client: channel, sender (a player's account name, or empty for the server itself) and payload
    //   (tes3mp.SendCoopChannel).
    // Every client of the server is a coop client: the version check (VersionCheck.hpp) refuses any other.
    // Server side: files/tes3mp/coop-server-scripts/coopchannel.lua (handlers per channel, echo and relay channels).
    namespace CoopChannel
    {
        using Listener = std::function<void(const std::string& sender, const std::string& payload)>;

        // Sends a message to the server scripts on this channel. False when offline or for an invalid channel or
        // payload (see PacketCoopChannel for the bounds)
        bool send(const std::string& channel, const std::string& payload);

        // Called for every message received on this channel
        void addListener(const std::string& channel, Listener listener);

        // P28, batch (e): called for every message received, whatever its channel (openmw.coop CoopMessage events)
        using AnyListener = std::function<void(
            const std::string& channel, const std::string& sender, const std::string& payload)>;
        void addAnyListener(AnyListener listener);

        // True when messages can be sent (connected and logged in)
        bool isOpen();

        // Hands a received message to the listeners. Called by ProcessorCoopChannel
        void receive(const BasePlayer::CoopChannelMessage& message);
    }
}

#endif // OPENMW_MWMP_COOPCHANNEL_HPP
