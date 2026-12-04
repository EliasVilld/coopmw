#include "CoopChannel.hpp"

#include <map>
#include <vector>

#include <components/openmw-mp/NetworkMessages.hpp>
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

    // Last real message box received (not a channel message): restored after a channel message so that the
    // answer to a dialog still open goes out with its own id and type
    mwmp::BasePlayer::GUIMessageBox& lastDialog()
    {
        static mwmp::BasePlayer::GUIMessageBox instance;
        return instance;
    }

    bool isOnline()
    {
        return mwmp::Main::isConnected() && mwmp::Main::get().getLocalPlayer()->isLoggedIn();
    }
}

bool mwmp::CoopChannel::send(const std::string& channel, const std::string& payload)
{
    if (!isOnline() || channel.empty() || channel.find('\n') != std::string::npos)
        return false;

    LocalPlayer* localPlayer = Main::get().getLocalPlayer();
    const BasePlayer::GUIMessageBox saved = localPlayer->guiMessageBox;

    localPlayer->guiMessageBox.id = Id;
    localPlayer->guiMessageBox.type = BasePlayer::GUIMessageBox::MessageBox;
    localPlayer->guiMessageBox.label.clear();
    localPlayer->guiMessageBox.data = channel + "\n" + payload;

    PlayerPacket* packet = Main::get().getNetworking()->getPlayerPacket(ID_GUI_MESSAGEBOX);
    packet->setPlayer(localPlayer);
    packet->setPriority(IMMEDIATE_PRIORITY); // T80: hit results and mods' messages at once
    packet->Send();
    packet->setPriority(HIGH_PRIORITY);

    localPlayer->guiMessageBox = saved;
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

namespace
{
    bool sGreeted = false; // coop.hello sent to the current server
}

void mwmp::CoopChannel::update()
{
    if (!sGreeted && isOnline())
        sGreeted = send("coop.hello", "");
}

bool mwmp::CoopChannel::isGreeted()
{
    return sGreeted;
}

void mwmp::CoopChannel::reset()
{
    sGreeted = false;
    lastDialog() = BasePlayer::GUIMessageBox();
}

bool mwmp::CoopChannel::receive(BasePlayer::GUIMessageBox& box)
{
    if (box.id != Id)
    {
        lastDialog() = box;
        return false;
    }

    const std::string message = box.label;
    box = lastDialog();

    const size_t first = message.find('\n');
    const size_t second = first == std::string::npos ? std::string::npos : message.find('\n', first + 1);
    if (second == std::string::npos)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "[COOP] malformed channel message ignored");
        return true;
    }
    const std::string channel = message.substr(0, first);
    const std::string sender = message.substr(first + 1, second - first - 1);
    const std::string payload = message.substr(second + 1);

    LOG_MESSAGE_SIMPLE(ClientExtension::traceLevel(), "[COOP] received on %s from '%s': %s", channel.c_str(),
        sender.c_str(), preview(payload).c_str());

    const auto range = listeners().equal_range(channel);
    for (auto it = range.first; it != range.second; ++it)
        it->second(sender, payload);
    for (const AnyListener& listener : anyListeners())
        listener(channel, sender, payload);
    return true;
}
