#ifndef OPENMW_MWMP_COOPCHANNEL_HPP
#define OPENMW_MWMP_COOPCHANNEL_HPP

#include <functional>
#include <string>

#include <components/openmw-mp/Base/BasePlayer.hpp>

namespace mwmp
{
    // P28, batch (c): generic channel between the client and the server scripts, carried by the TES3MP 0.8.1
    // ID_GUI_MESSAGEBOX packet with a reserved id (no protocol change, the official server binary is enough):
    // - client -> server: a message box answer (server script event OnGUIAction, id CoopChannel::Id),
    //   data = "<channel>\n<payload>";
    // - server -> client: a message box (tes3mp.MessageBox, same id) that this client intercepts and never shows,
    //   label = "<channel>\n<sender>\n<payload>" (sender: a player name, or empty for the server itself).
    // Server side: coop/serveur/custom/coopchannel.lua (handlers per channel, echo and relay channels).
    namespace CoopChannel
    {
        constexpr int Id = 31971;

        using Listener = std::function<void(const std::string& sender, const std::string& payload)>;

        // Sends a message to the server scripts on this channel. False when offline
        bool send(const std::string& channel, const std::string& payload);

        // Called for every message received on this channel
        void addListener(const std::string& channel, Listener listener);

        // P28, batch (e): called for every message received, whatever its channel (openmw.coop CoopMessage events)
        using AnyListener = std::function<void(
            const std::string& channel, const std::string& sender, const std::string& payload)>;
        void addAnyListener(AnyListener listener);

        // Once logged in, tells the server scripts that this client is a coop client (channel "coop.hello"): only
        // coop clients get relayed messages. Called every frame by LocalPlayer
        void update();

        // P115: coop.hello sent to the current server; reset() forgets it (and the last real dialog) when the client
        // goes back to the server browser, so a reconnection greets again
        bool isGreeted();
        void reset();

        // Handles a received message box if it belongs to the channel (it is then never shown). Called first by
        // ProcessorGUIMessageBox; keeps the state of a real dialog awaiting the player's answer
        bool receive(BasePlayer::GUIMessageBox& box);
    }
}

#endif // OPENMW_MWMP_COOPCHANNEL_HPP
