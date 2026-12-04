#include "CoopChannel.hpp"

#include <map>
#include <vector>

#include <components/openmw-mp/NetworkMessages.hpp>
#include <components/openmw-mp/Packets/Player/PacketCoopChannel.hpp>
#include <components/openmw-mp/TimedLog.hpp>

#include "LocalPlayer.hpp"
#include "ClientExtension.hpp"
#include "Main.hpp"
#include "Networking.hpp"

namespace
{
    // Payload as logged: at most 200 characters, the size of the rest given (a mod may send up to 4 KB) (T55, F6)
    std::string preview(const std::string& payload)
    {
        constexpr std::size_t limit = 200;
        if (payload.size() <= limit)
            return payload;
        return payload.substr(0, limit) + "... (" + std::to_string(payload.size()) + " bytes)";
    }

    std::multimap<std::string, mwmp::CoopChannel::Listener>& listeners()
    {
        static std::multimap<std::string, mwmp::CoopChannel::Listener> instance;
        return instance;
    }

    std::vector<mwmp::CoopChannel::AnyListener>& anyListeners()
    {
        static std::vector<mwmp::CoopChannel::AnyListener> instance;
        return instance;
    }

    bool isOnline()
    {
        return mwmp::Main::isConnected() && mwmp::Main::get().getLocalPlayer()->isLoggedIn();
    }
}

bool mwmp::CoopChannel::send(const std::string& channel, const std::string& payload)
{
    if (!isOnline() || channel.empty() || channel.size() > PacketCoopChannel::MaxChannelSize)
        return false;
    if (payload.size() > PacketCoopChannel::MaxPayloadSize)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "[COOP] message on %s not sent: payload of %zu bytes, limit %zu",
            channel.c_str(), payload.size(), PacketCoopChannel::MaxPayloadSize);
        return false;
    }

    LocalPlayer* localPlayer = Main::get().getLocalPlayer();
    localPlayer->coopChannel.channel = channel;
    localPlayer->coopChannel.sender.clear();
    localPlayer->coopChannel.payload = payload;

    PlayerPacket* packet = Main::get().getNetworking()->getPlayerPacket(ID_COOP_CHANNEL);
    packet->setPlayer(localPlayer);
    packet->setPriority(IMMEDIATE_PRIORITY); // T80: hit results and mods' messages at once
    packet->Send();
    packet->setPriority(HIGH_PRIORITY);

    LOG_MESSAGE_SIMPLE(ClientExtension::traceLevel(), "[COOP] sent on %s: %s", channel.c_str(), preview(payload).c_str());
    return true;
}

void mwmp::CoopChannel::addListener(const std::string& channel, Listener listener)
{
    listeners().emplace(channel, std::move(listener));
}

void mwmp::CoopChannel::addAnyListener(AnyListener listener)
{
    anyListeners().push_back(std::move(listener));
}

bool mwmp::CoopChannel::isOpen()
{
    return isOnline();
}

void mwmp::CoopChannel::receive(const BasePlayer::CoopChannelMessage& message)
{
    const std::string& channel = message.channel;
    const std::string& sender = message.sender;
    const std::string& payload = message.payload;

    LOG_MESSAGE_SIMPLE(ClientExtension::traceLevel(), "[COOP] received on %s from '%s': %s", channel.c_str(),
        sender.c_str(), preview(payload).c_str());

    const auto range = listeners().equal_range(channel);
    for (auto it = range.first; it != range.second; ++it)
        it->second(sender, payload);
    for (const AnyListener& listener : anyListeners())
        listener(channel, sender, payload);
}
