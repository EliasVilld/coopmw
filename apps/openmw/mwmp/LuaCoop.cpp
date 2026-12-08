#include "LuaCoop.hpp"

#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <set>
#include <stdexcept>
#include <vector>

#include <components/esm3/loadarmo.hpp>
#include <components/esm3/loadclot.hpp>
#include <components/esm3/loadench.hpp>
#include <components/esm3/loadweap.hpp>
#include <components/lua/serialization.hpp>
#include <components/openmw-mp/TimedLog.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwlua/context.hpp"
#include "../mwlua/luaevents.hpp"
#include "../mwlua/luamanagerimp.hpp"
#include "../mwlua/object.hpp"
#include "../mwmechanics/stat.hpp"
#include "../mwworld/esmstore.hpp"

#include "ClientSettings.hpp"
#include "CoopChannel.hpp"
#include "DedicatedPlayer.hpp"
#include "GameSettingsSync.hpp"
#include "LocalPlayer.hpp"
#include "LuaHooks.hpp"
#include "ClientExtension.hpp"
#include "HitResult.hpp"
#include "Main.hpp"
#include "PlayerRegistry.hpp"

// Wire format of a non-string payload: "lua1:" followed by one value:
//   n                  nil
//   T / F              true / false
//   d<number>;         number (printf %.17g)
//   s<length>:<bytes>  string
//   t<key><value>...e  table (keys and values are values)
// A string payload is sent as is, unless it starts with "lua1:" (it is then encoded too).

namespace
{
    constexpr const char* sPrefix = "lua1:";
    constexpr size_t sPrefixSize = 5;
    constexpr int sMaxDepth = 32;
    constexpr const char* sEventName = "CoopMessage";

    struct Message
    {
        std::string mChannel;
        std::string mSender;
        std::string mPayload;
    };

    std::mutex sMutex;
    std::vector<Message> sPending;

    // The global scripts' event queue and serializer (taken when the global package is made)
    MWLua::LuaEvents* sGlobalEvents = nullptr;
    const LuaUtil::UserdataSerializer* sGlobalSerializer = nullptr;
    LuaUtil::LuaState* sLua = nullptr;
    MWLua::LuaManager* sManager = nullptr;

    bool isOnline()
    {
        return mwmp::Main::isConnected() && mwmp::Main::get().getLocalPlayer()->isLoggedIn();
    }

    void push(Message message)
    {
        std::lock_guard<std::mutex> lock(sMutex);
        sPending.push_back(std::move(message));
    }

    void registerListener()
    {
        static bool registered = false;
        if (registered)
            return;
        registered = true;
        mwmp::CoopChannel::addAnyListener(
            [](const std::string& channel, const std::string& sender, const std::string& payload) {
                push({ channel, sender, payload });
            });
    }

    void encodeValue(const sol::object& value, std::string& out, int depth, std::set<const void*>& tables)
    {
        switch (value.get_type())
        {
            case sol::type::lua_nil:
            case sol::type::none:
                out += 'n';
                return;
            case sol::type::boolean:
                out += value.as<bool>() ? 'T' : 'F';
                return;
            case sol::type::number:
            {
                char buffer[64];
                std::snprintf(buffer, sizeof(buffer), "d%.17g;", value.as<double>());
                out += buffer;
                return;
            }
            case sol::type::string:
            {
                const std::string text = value.as<std::string>();
                if (text.find('\0') != std::string::npos)
                    throw std::runtime_error("openmw.coop: a string holding a zero byte can't be sent");
                out += 's' + std::to_string(text.size()) + ':' + text;
                return;
            }
            case sol::type::table:
            {
                const sol::table table = value.as<sol::table>();
                if (depth >= sMaxDepth)
                    throw std::runtime_error("openmw.coop: tables nested too deep (limit 32)");
                if (!tables.insert(table.pointer()).second)
                    throw std::runtime_error("openmw.coop: a cyclic table can't be sent");
                out += 't';
                for (const auto& [key, item] : table)
                {
                    const sol::type keyType = key.get_type();
                    if (keyType != sol::type::string && keyType != sol::type::number && keyType != sol::type::boolean)
                        throw std::runtime_error(
                            "openmw.coop: table keys must be strings, numbers or booleans");
                    encodeValue(key, out, depth + 1, tables);
                    encodeValue(item, out, depth + 1, tables);
                }
                out += 'e';
                tables.erase(table.pointer());
                return;
            }
            default:
                break;
        }
        throw std::runtime_error("openmw.coop: a " + std::string(sol::type_name(value.lua_state(), value.get_type()))
            + " can't be sent (only nil, booleans, numbers, strings and tables of these; no functions, userdata"
              " or game objects)");
    }

    std::optional<sol::object> decodeValue(sol::state_view& lua, const std::string& wire, size_t& pos, int depth)
    {
        if (pos >= wire.size() || depth > sMaxDepth)
            return std::nullopt;
        const char tag = wire[pos++];
        switch (tag)
        {
            case 'n':
                return sol::make_object(lua, sol::lua_nil);
            case 'T':
                return sol::make_object(lua, true);
            case 'F':
                return sol::make_object(lua, false);
            case 'd':
            {
                const size_t end = wire.find(';', pos);
                if (end == std::string::npos)
                    return std::nullopt;
                const std::string number = wire.substr(pos, end - pos);
                char* parsedEnd = nullptr;
                const double value = std::strtod(number.c_str(), &parsedEnd);
                if (number.empty() || parsedEnd != number.c_str() + number.size())
                    return std::nullopt;
                pos = end + 1;
                return sol::make_object(lua, value);
            }
            case 's':
            {
                const size_t colon = wire.find(':', pos);
                if (colon == std::string::npos || colon == pos || colon - pos > 9)
                    return std::nullopt;
                for (size_t i = pos; i < colon; ++i)
                    if (wire[i] < '0' || wire[i] > '9')
                        return std::nullopt;
                const size_t length = std::stoul(wire.substr(pos, colon - pos));
                if (colon + 1 + length > wire.size())
                    return std::nullopt;
                pos = colon + 1 + length;
                return sol::make_object(lua, wire.substr(colon + 1, length));
            }
            case 't':
            {
                sol::table table = lua.create_table();
                while (pos < wire.size() && wire[pos] != 'e')
                {
                    const auto key = decodeValue(lua, wire, pos, depth + 1);
                    if (!key || key->get_type() == sol::type::lua_nil)
                        return std::nullopt;
                    const auto item = decodeValue(lua, wire, pos, depth + 1);
                    if (!item)
                        return std::nullopt;
                    table[*key] = *item;
                }
                if (pos >= wire.size())
                    return std::nullopt;
                ++pos; // 'e'
                return table;
            }
            default:
                return std::nullopt;
        }
    }

    // The constant effect enchantment of an item from its id, nullptr if none (or if the item is not known here)
    const ESM::Enchantment* findConstantEnchantment(const std::string& itemId)
    {
        if (itemId.empty())
            return nullptr;
        const MWWorld::ESMStore& store = *MWBase::Environment::get().getESMStore();
        const ESM::RefId id = ESM::RefId::stringRefId(itemId);
        ESM::RefId enchantmentId;
        if (const ESM::Armor* armor = store.get<ESM::Armor>().search(id))
            enchantmentId = armor->mEnchant;
        else if (const ESM::Clothing* clothing = store.get<ESM::Clothing>().search(id))
            enchantmentId = clothing->mEnchant;
        else if (const ESM::Weapon* weapon = store.get<ESM::Weapon>().search(id))
            enchantmentId = weapon->mEnchant;
        if (enchantmentId.empty())
            return nullptr;
        const ESM::Enchantment* enchantment = store.get<ESM::Enchantment>().search(enchantmentId);
        return enchantment != nullptr && enchantment->mData.mType == ESM::Enchantment::ConstantEffect ? enchantment
                                                                                                     : nullptr;
    }

    // Abilities, then worn items of constant effect
    void addPermanentEffects(sol::state_view& lua, sol::table& effects, const mwmp::DedicatedPlayer& ally)
    {
        const auto add = [&](const ESM::RefId& effectId) {
            sol::table entry(lua, sol::create);
            entry["id"] = effectId.serializeText();
            entry["constant"] = true;
            effects.add(entry);
        };
        for (const mwmp::DedicatedPlayer::StatusSpell& status : ally.getStatusSpells())
        {
            if (!status.mAbility)
                continue;
            for (const ESM::ActiveEffect& effect : status.mSpell.params.mEffects)
                add(effect.mEffectId);
        }
        for (const mwmp::Item& item : ally.equipmentItems)
        {
            if (const ESM::Enchantment* enchantment = findConstantEnchantment(item.refId))
                for (const ESM::IndexedENAMstruct& effect : enchantment->mEffects.mList)
                    add(effect.mData.mEffectID);
        }
    }

    sol::table makeAlly(sol::state_view& lua, const mwmp::DedicatedPlayer& ally)
    {
        sol::table result(lua, sol::create);
        result["id"] = std::string(ally.guid.ToString());
        result["name"] = ally.npc.mName;
        result["level"] = ally.creatureStats.mLevel;
        result["isDead"] = ally.creatureStats.mDead;

        constexpr const char* names[] = { "health", "magicka", "fatigue" };
        for (int i = 0; i < 3; ++i)
        {
            MWMechanics::DynamicStat<float> value;
            value.readState(ally.creatureStats.mDynamic[i]);
            sol::table stat(lua, sol::create);
            stat["current"] = i == 0 && ally.creatureStats.mDead ? 0.f : value.getCurrent();
            stat["max"] = value.getModified();
            result[names[i]] = stat;
        }

        sol::table effects(lua, sol::create);
        for (const mwmp::DedicatedPlayer::StatusSpell& status : ally.getStatusSpells())
        {
            if (status.mAbility)
                continue;
            for (const ESM::ActiveEffect& effect : status.mSpell.params.mEffects)
            {
                sol::table entry(lua, sol::create);
                entry["id"] = effect.mEffectId.serializeText();
                if (!status.mPermanent && effect.mDuration != -1.f)
                    entry["timeLeft"] = effect.mTimeLeft;
                effects.add(entry);
            }
        }
        if (mwmp::ClientSettings::allyPermanentEffects())
            addPermanentEffects(lua, effects, ally);
        result["effects"] = effects;
        return result;
    }

    sol::table getAllies(sol::state_view lua)
    {
        using namespace mwmp;
        sol::table result(lua, sol::create);
        if (!isOnline() || !GameSettingsSync::getCoopSetting(GameSettingsSync::SETTING_SHOW_ALLY_STATUS, false))
            return result;
        for (const RakNet::RakNetGUID& guid : Main::get().getLocalPlayer()->alliedPlayers)
        {
            const DedicatedPlayer* ally = PlayerRegistry::getPlayer(guid);
            if (ally != nullptr && !ally->npc.mName.empty())
                result.add(makeAlly(lua, *ally));
        }
        return result;
    }

    MWWorld::CellStore* cellOf(const sol::object& cell)
    {
        if (cell.is<MWLua::GCell>())
            return cell.as<MWLua::GCell>().mStore;
        if (cell.is<MWLua::LCell>())
            return cell.as<MWLua::LCell>().mStore;
        throw std::runtime_error("openmw.coop.isAuthority: a cell is expected");
    }
}

std::string mwmp::LuaCoop::encode(const sol::object& value)
{
    if (value.get_type() == sol::type::string)
    {
        const std::string text = value.as<std::string>();
        if (text.compare(0, sPrefixSize, sPrefix) != 0)
        {
            if (text.find('\0') != std::string::npos)
                throw std::runtime_error("openmw.coop: a string holding a zero byte can't be sent");
            return text;
        }
    }
    std::string out = sPrefix;
    std::set<const void*> tables;
    encodeValue(value, out, 0, tables);
    return out;
}

std::optional<sol::object> mwmp::LuaCoop::decode(sol::state_view lua, const std::string& wire)
{
    if (wire.compare(0, sPrefixSize, sPrefix) != 0)
        return sol::make_object(lua, wire);
    size_t pos = sPrefixSize;
    auto value = decodeValue(lua, wire, pos, 0);
    if (!value || pos != wire.size())
        return std::nullopt;
    return value;
}

sol::table mwmp::LuaCoop::initPackage(const MWLua::Context& context)
{
    registerListener();
    sLua = context.mLua;
    sManager = context.mLuaManager;
    if (context.mType == MWLua::Context::Global)
    {
        sGlobalEvents = context.mLuaEvents;
        sGlobalSerializer = context.mSerializer;
    }

    sol::state_view lua = context.sol();
    sol::table api(lua, sol::create);

    api["isOnline"] = []() { return isOnline(); };

    api["isAuthority"] = [](const sol::object& cell) { return LuaHooks::hasAuthority(cellOf(cell)); };

    api["getAllies"] = [](sol::this_state state) { return getAllies(sol::state_view(state)); };

    MWLua::LuaManager* manager = context.mLuaManager;
    api["request"] = [manager](const std::string& channel, const sol::object& payload) {
        if (channel.empty() || channel.size() > 64 || channel.find('\n') != std::string::npos)
            throw std::runtime_error("openmw.coop.request: the channel must be 1 to 64 characters, without newline");
        // The engine's own channels are refused, so a mod cannot forge a hit result (coop.echo and coop.relay
        // stay open to mods)
        if (channel == HitResult::Channel)
            throw std::runtime_error("openmw.coop.request: the channel " + channel + " is reserved to the engine");
        std::string wire = encode(payload);
        if (wire.size() > MaxPayloadSize)
            throw std::runtime_error("openmw.coop.request: payload too large (" + std::to_string(wire.size())
                + " bytes once serialized, limit " + std::to_string(MaxPayloadSize) + ")");
        if (!isOnline())
        {
            // Single player: delivered locally, through the same CoopMessage event as online
            push({ channel, "", std::move(wire) });
            return true;
        }
        // Sent from the main thread (Lua may run in the worker thread)
        manager->addAction(
            [channel, wire = std::move(wire)]() {
                if (!CoopChannel::send(channel, wire))
                    LOG_MESSAGE_SIMPLE(
                        TimedLog::LOG_WARN, "openmw.coop: request on %s not sent (offline)", channel.c_str());
            },
            "openmw.coop.request");
        return true;
    };

    HitResult::addToApi(api, manager); // openmw.coop._sendHitResult, internal

    return LuaUtil::makeReadOnly(api);
}

void mwmp::LuaCoop::deliverPending(MWLua::LuaManager& manager)
{
    std::vector<Message> messages;
    {
        std::lock_guard<std::mutex> lock(sMutex);
        messages.swap(sPending);
    }
    if (messages.empty() || sLua == nullptr)
        return;

    const MWWorld::Ptr player = MWBase::Environment::get().getWorld()->getPlayerPtr();
    // Writes made while handling a message are arbitrated like autonomous logic: every coop client gets the
    // message, the one with authority over the cell shares the writes
    LuaHooks::OriginScope origin(LuaHooks::Autonomous);
    sLua->protectedCall([&](LuaUtil::LuaView& view) {
        sol::state_view lua = view.sol();
        for (const Message& message : messages)
        {
            const auto payload = decode(lua, message.mPayload);
            if (!payload)
            {
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "openmw.coop: malformed payload on %s ignored",
                    message.mChannel.c_str());
                continue;
            }
            if (message.mChannel == HitResult::Channel) // replayed on the copy, then CoopMessage as usual
                HitResult::apply(manager, lua, message.mSender, *payload);
            sol::table data(lua, sol::create);
            data["channel"] = message.mChannel;
            data["sender"] = message.mSender;
            data["payload"] = *payload;
            if (sGlobalEvents != nullptr)
                sGlobalEvents->addGlobalEvent({ sEventName, LuaUtil::serialize(data, sGlobalSerializer) });
            if (!player.isEmpty())
                manager.sendLocalEvent(player, sEventName, data);
            LOG_MESSAGE_SIMPLE(ClientExtension::traceLevel(), "openmw.coop: CoopMessage on %s from '%s'",
                message.mChannel.c_str(), message.mSender.c_str());
        }
    });
}

void mwmp::LuaCoop::reset()
{
    std::lock_guard<std::mutex> lock(sMutex);
    sPending.clear();
}
