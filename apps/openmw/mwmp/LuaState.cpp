#include "LuaState.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <vector>

#include <Base64.h>

#include <components/openmw-mp/TimedLog.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwlua/luamanagerimp.hpp"
#include "../mwlua/playerscripts.hpp"
#include "../mwworld/datetimemanager.hpp"

#include "CoopChannel.hpp"
#include "LocalPlayer.hpp"
#include "Main.hpp"
#include "Networking.hpp"

namespace
{
    using Clock = std::chrono::steady_clock;

    const std::string Channel = "lua.state";
    constexpr std::size_t ChunkSize = 3000;
    // Most chunks the server keeps for one state: MAX_CHUNKS of files/tes3mp/coop-server-scripts/coopluastate.lua,
    // keep both equal (with ChunkSize = CHUNK there). A bigger state is not sent: the server would refuse it.
    constexpr std::size_t MaxChunks = 64;
    constexpr double AnswerTimeoutSec = 10.0;
    constexpr double DefaultPeriodSec = 60.0;

    // Lua updates held from the connection until the kept state is restored (read by the Lua worker thread)
    std::atomic<bool> sHold{ false };
    Clock::time_point sHoldStart;

    void setHold(bool hold)
    {
        if (hold == sHold.load())
            return;
        sHold = hold;
        if (hold)
        {
            sHoldStart = Clock::now();
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[LUASTATE] Lua updates held until the state is restored");
        }
        else
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[LUASTATE] Lua updates released after %.2f s",
                std::chrono::duration<double>(Clock::now() - sHoldStart).count());
    }

    // Scripts kept, by path: data and timers as saved by ScriptsContainer::save
    struct Saved
    {
        std::string mData;
        std::vector<ESM::LuaTimer> mTimers;
    };
    using SavedMap = std::map<std::string, Saved>;

    enum class Step
    {
        Offline,   // not logged in, or back to the browser
        Requested, // "get" sent, waiting for "end"
        Restoring, // reload requested, waiting for beforeReload
        Running    // captures every period
    };

    struct State
    {
        Step mStep = Step::Offline;
        Clock::time_point mRequestTime;
        Clock::time_point mNextCapture;
        double mPeriodSec = DefaultPeriodSec;
        bool mHost = false;
        std::set<std::string> mServerScripts;
        std::string mServerPlayerB64, mGlobalB64;
        // restoration pending (filled when "end" comes, applied by beforeReload)
        SavedMap mRestorePlayer, mRestoreGlobal;
        double mRestorePlayerTime = 0, mRestoreGlobalTime = 0;
        // last blobs written or sent (a capture only writes or sends what changed)
        std::string mLastLocal, mLastServerPlayer, mLastGlobal;
        unsigned mSeq = 0;
        bool mListening = false;
        // paths reset by /luastatereset, left out of every capture until the next connection, and the
        // resets not applied yet ("local" or "server", path)
        std::set<std::string> mExcluded;
        std::vector<std::pair<std::string, std::string>> mPendingResets;
    };

    State& state()
    {
        static State s;
        return s;
    }

    // from the connection on, the scripts wait for their kept state, as onLoad comes first in a loaded
    // game: the game starts a few seconds before the login (character received from the server), and the state comes
    // after the login. Not during the creation of a new character (chargen asked by the server): the mods run there
    // as in a new game, and nothing is kept for them yet. Main thread only (reads the local player).
    bool refreshHold()
    {
        bool hold = false;
        if (mwmp::Main::isInitialized() && mwmp::Main::isConnected())
        {
            mwmp::LocalPlayer& player = *mwmp::Main::get().getLocalPlayer();
            if (player.isLoggedIn())
                hold = state().mStep != Step::Running;
            else
                hold = !(player.charGenState.endStage > 1 && !player.charGenState.isFinished);
        }
        setHold(hold);
        return hold;
    }

    double simulationTime()
    {
        return MWBase::Environment::get().getWorld()->getTimeManager()->getSimulationTime();
    }

    // Binary blob: "LST1", simulation time of the capture, count, then per script: path, data, timers
    void putU32(std::string& out, uint32_t v)
    {
        char b[4];
        std::memcpy(b, &v, 4);
        out.append(b, 4);
    }
    void putF64(std::string& out, double v)
    {
        char b[8];
        std::memcpy(b, &v, 8);
        out.append(b, 8);
    }
    void putStr(std::string& out, const std::string& s)
    {
        putU32(out, static_cast<uint32_t>(s.size()));
        out += s;
    }

    struct Reader
    {
        const std::string& mIn;
        std::size_t mPos = 0;
        bool mOk = true;
        bool need(std::size_t n)
        {
            if (mPos + n > mIn.size())
                mOk = false;
            return mOk;
        }
        uint32_t u32()
        {
            uint32_t v = 0;
            if (need(4))
                std::memcpy(&v, mIn.data() + mPos, 4);
            mPos += 4;
            return v;
        }
        double f64()
        {
            double v = 0;
            if (need(8))
                std::memcpy(&v, mIn.data() + mPos, 8);
            mPos += 8;
            return v;
        }
        std::string str()
        {
            uint32_t n = u32();
            if (!need(n))
                return {};
            std::string s = mIn.substr(mPos, n);
            mPos += n;
            return s;
        }
    };

    std::string encode(const SavedMap& scripts, double time)
    {
        if (scripts.empty())
            return {};
        std::string out = "LST1";
        putF64(out, time);
        putU32(out, static_cast<uint32_t>(scripts.size()));
        for (const auto& [path, saved] : scripts)
        {
            putStr(out, path);
            putStr(out, saved.mData);
            putU32(out, static_cast<uint32_t>(saved.mTimers.size()));
            for (const ESM::LuaTimer& t : saved.mTimers)
            {
                out += static_cast<char>(t.mType == ESM::LuaTimer::Type::GAME_TIME ? 1 : 0);
                putF64(out, t.mTime);
                putStr(out, t.mCallbackName);
                putStr(out, t.mCallbackArgument);
            }
        }
        return out;
    }

    bool decode(const std::string& in, SavedMap& scripts, double& time)
    {
        if (in.size() < 4 || in.compare(0, 4, "LST1") != 0)
            return false;
        Reader r{ in, 4 };
        time = r.f64();
        uint32_t count = r.u32();
        for (uint32_t i = 0; i < count && r.mOk; ++i)
        {
            std::string path = r.str();
            Saved saved;
            saved.mData = r.str();
            uint32_t timers = r.u32();
            for (uint32_t j = 0; j < timers && r.mOk; ++j)
            {
                ESM::LuaTimer t;
                char type = r.need(1) ? in[r.mPos] : 0;
                r.mPos += 1;
                t.mType = type ? ESM::LuaTimer::Type::GAME_TIME : ESM::LuaTimer::Type::SIMULATION_TIME;
                t.mTime = r.f64();
                t.mCallbackName = r.str();
                t.mCallbackArgument = r.str();
                saved.mTimers.push_back(std::move(t));
            }
            scripts[path] = std::move(saved);
        }
        return r.mOk;
    }

    bool isBuiltIn(const std::string& path)
    {
        return path.rfind("scripts/omw/", 0) == 0;
    }

    // Kept scripts of a container capture: not built-in, with data or timers
    SavedMap toMap(const LuaUtil::ScriptsConfiguration& cfg, const ESM::LuaScripts& data)
    {
        SavedMap map;
        for (const ESM::LuaScript& s : data.mScripts)
        {
            if (s.mScriptId < 0 || static_cast<std::size_t>(s.mScriptId) >= cfg.size())
                continue;
            std::string path(cfg[s.mScriptId].mScriptPath.value());
            if (isBuiltIn(path) || (s.mData.empty() && s.mTimers.empty()))
                continue;
            map[path] = Saved{ s.mData, s.mTimers };
        }
        return map;
    }

    // Replaces the data of the scripts found in `restored` (simulation timers moved to the current simulation time).
    // a restored script missing from `data` is added, as a saved game would have it. With the Lua updates
    // held until the restoration, a container may never have been loaded: it then saves only the scripts that already
    // had data, and an auto-started script without an entry would start again from onInit.
    int merge(const LuaUtil::ScriptsConfiguration& cfg, ESM::LuaScripts& data, const SavedMap& restored,
        double savedTime)
    {
        int count = 0;
        const double shift = simulationTime() - savedTime;
        std::set<std::string> found;
        auto apply = [&](ESM::LuaScript& s, const Saved& saved) {
            s.mData = saved.mData;
            s.mTimers = saved.mTimers;
            for (ESM::LuaTimer& t : s.mTimers)
            {
                if (t.mType == ESM::LuaTimer::Type::SIMULATION_TIME)
                    t.mTime += shift;
            }
            ++count;
        };
        for (ESM::LuaScript& s : data.mScripts)
        {
            if (s.mScriptId < 0 || static_cast<std::size_t>(s.mScriptId) >= cfg.size())
                continue;
            std::string path(cfg[s.mScriptId].mScriptPath.value());
            auto it = restored.find(path);
            if (it == restored.end())
                continue;
            apply(s, it->second);
            found.insert(std::move(path));
        }
        for (const auto& [path, saved] : restored)
        {
            if (found.count(path))
                continue;
            const std::optional<int> id = cfg.findId(VFS::Path::Normalized(path));
            if (!id)
                continue;
            ESM::LuaScript s;
            s.mScriptId = *id;
            apply(s, saved);
            data.mScripts.push_back(std::move(s));
        }
        return count;
    }

    std::string sanitize(std::string s)
    {
        for (char& c : s)
        {
            if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '.')
                c = '_';
        }
        return s;
    }

    // <user config>/coop-luastate/<server address>_<port>/<character>.bin
    std::filesystem::path localFile()
    {
        const mwmp::Main& main = mwmp::Main::get();
        std::string server = main.getNetworking()->serverAddress().ToString(true, '_');
        return mwmp::Main::getUserConfigPath() / "coop-luastate" / sanitize(server)
            / (sanitize(main.getLocalPlayer()->npc.mName) + ".bin");
    }

    std::string readLocal()
    {
        std::ifstream file(localFile(), std::ios::binary);
        if (!file)
            return {};
        std::ostringstream out;
        out << file.rdbuf();
        return out.str();
    }

    void writeLocal(const std::string& blob)
    {
        std::filesystem::path path = localFile();
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        std::filesystem::path tmp = path;
        tmp += ".tmp";
        {
            std::ofstream file(tmp, std::ios::binary | std::ios::trunc);
            file.write(blob.data(), static_cast<std::streamsize>(blob.size()));
            if (!file)
            {
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "[LUASTATE] cannot write %s", tmp.string().c_str());
                return;
            }
        }
        std::filesystem::rename(tmp, path, ec);
        if (ec)
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "[LUASTATE] cannot write %s: %s", path.string().c_str(),
                ec.message().c_str());
    }

    // The largest scripts of a state, for a warning: "path (N bytes), ..."
    std::string largestScripts(const SavedMap& scripts)
    {
        std::vector<std::pair<std::size_t, std::string>> sizes;
        for (const auto& [path, saved] : scripts)
            sizes.emplace_back(saved.mData.size(), path);
        std::sort(sizes.rbegin(), sizes.rend());
        std::string out;
        for (std::size_t i = 0; i < sizes.size() && i < 3; ++i)
            out += (i ? ", " : "") + sizes[i].second + " (" + std::to_string(sizes[i].first) + " bytes)";
        return out;
    }

    void sendToServer(const char* kind, const std::string& blob, const SavedMap& scripts)
    {
        State& s = state();
        // An empty state (all scripts reset) is sent as an empty chunk; Base64::Encode overruns on less than
        // 2 bytes (in_len - 2 wraps around)
        const std::string b64 = blob.empty() ? std::string() : Base64::Base64::Encode(blob);
        const std::size_t n = std::max<std::size_t>(1, (b64.size() + ChunkSize - 1) / ChunkSize);
        if (n > MaxChunks)
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN,
                "[LUASTATE] %s state not sent to the server: %zu characters once encoded, more than it keeps (%zu "
                "chunks of %zu); largest scripts: %s",
                kind, b64.size(), MaxChunks, ChunkSize, largestScripts(scripts).c_str());
            return;
        }
        ++s.mSeq;
        for (std::size_t i = 0; i < n; ++i)
        {
            mwmp::CoopChannel::send(Channel,
                std::string("put ") + kind + " " + std::to_string(s.mSeq) + " " + std::to_string(i + 1) + "/"
                    + std::to_string(n) + " " + b64.substr(i * ChunkSize, ChunkSize));
        }
    }

    void listen()
    {
        State& s = state();
        if (s.mListening)
            return;
        s.mListening = true;
        mwmp::CoopChannel::addListener(Channel, [](const std::string&, const std::string& payload) {
            State& st = state();
            if (payload.rfind("host ", 0) == 0)
            {
                st.mHost = payload == "host 1";
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[LUASTATE] host=%d", st.mHost ? 1 : 0);
            }
            else if (payload.rfind("period ", 0) == 0)
            {
                double sec = std::atof(payload.c_str() + 7);
                if (sec >= 1)
                {
                    st.mPeriodSec = sec;
                    st.mNextCapture = std::min(st.mNextCapture, Clock::now() + std::chrono::milliseconds(
                        static_cast<long long>(sec * 1000)));
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[LUASTATE] capture period %.0f s", sec);
                }
            }
            else if (payload.rfind("scripts ", 0) == 0)
            {
                st.mServerScripts.clear();
                std::stringstream list(payload.substr(8));
                std::string path;
                while (std::getline(list, path, ';'))
                {
                    if (!path.empty())
                        st.mServerScripts.insert(std::string(VFS::Path::Normalized(path).value()));
                }
            }
            else if (payload.rfind("data ", 0) == 0 && st.mStep == Step::Requested)
            {
                // "data <player|global> <i>/<n> <chunk>": chunks come in order on the reliable channel
                std::istringstream in(payload.substr(5));
                std::string kind, part, chunk;
                in >> kind >> part;
                std::getline(in, chunk);
                if (!chunk.empty() && chunk[0] == ' ')
                    chunk.erase(0, 1);
                if (part.rfind("1/", 0) == 0)
                    (kind == "global" ? st.mGlobalB64 : st.mServerPlayerB64).clear();
                (kind == "global" ? st.mGlobalB64 : st.mServerPlayerB64) += chunk;
            }
            else if (payload.rfind("reset ", 0) == 0)
            {
                // "reset <local|server> <path>", applied at the next capture (main thread, Lua idle)
                std::istringstream in(payload.substr(6));
                std::string kind, path;
                in >> kind;
                std::getline(in, path);
                if (!path.empty() && path[0] == ' ')
                    path.erase(0, 1);
                if ((kind == "local" || kind == "server") && !path.empty())
                    st.mPendingResets.emplace_back(kind, std::string(VFS::Path::Normalized(path).value()));
            }
            else if (payload == "end" && st.mStep == Step::Requested)
                st.mRequestTime = Clock::time_point(); // answer complete: restore at the next frame
        });
    }

    // Reads the local file and the server answer, then asks the engine for a script reload (onLoad)
    void prepareRestore(MWLua::LuaManager& lua, bool answered)
    {
        State& s = state();
        s.mRestorePlayer.clear();
        s.mRestoreGlobal.clear();
        SavedMap fromServer;
        double serverTime = 0, localTime = 0;
        std::string decoded;
        if (!s.mServerPlayerB64.empty() && Base64::Base64::Decode(s.mServerPlayerB64, decoded).empty())
            decode(decoded, fromServer, serverTime);
        SavedMap local;
        decode(readLocal(), local, localTime);
        // personal scripts from the file, server-kept player scripts from the server
        for (auto& [path, saved] : local)
        {
            if (!s.mServerScripts.count(path))
                s.mRestorePlayer[path] = saved;
        }
        for (auto& [path, saved] : fromServer)
        {
            if (s.mServerScripts.count(path))
                s.mRestorePlayer[path] = saved;
        }
        s.mRestorePlayerTime = local.empty() ? serverTime : localTime;
        decoded.clear();
        if (!s.mGlobalB64.empty() && Base64::Base64::Decode(s.mGlobalB64, decoded).empty())
            decode(decoded, s.mRestoreGlobal, s.mRestoreGlobalTime);
        s.mServerPlayerB64.clear();
        s.mGlobalB64.clear();
        if (!answered)
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN,
                "[LUASTATE] no answer from the server (custom/coopluastate.lua missing?): personal state only");
        if (s.mRestorePlayer.empty() && s.mRestoreGlobal.empty())
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[LUASTATE] restored 0 player / 0 global script(s) (nothing kept)");
            s.mStep = Step::Running;
            s.mNextCapture = Clock::now() + std::chrono::milliseconds(static_cast<long long>(s.mPeriodSec * 1000));
            return;
        }
        s.mStep = Step::Restoring;
        lua.reloadAllScripts();
    }

    // resets asked by the server, then paths excluded until the next connection
    void applyResets(SavedMap& player, SavedMap& global)
    {
        State& s = state();
        for (const auto& [kind, path] : s.mPendingResets)
        {
            const bool removed = player.count(path) || global.count(path);
            s.mExcluded.insert(path);
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[LUASTATE] reset %s %s: %s", kind.c_str(), path.c_str(),
                removed ? "removed" : "not kept");
        }
        s.mPendingResets.clear();
        for (const std::string& path : s.mExcluded)
        {
            player.erase(path);
            global.erase(path);
        }
    }

    void capture(SavedMap player, SavedMap global)
    {
        State& s = state();
        applyResets(player, global);
        SavedMap personal, serverPlayer;
        for (const auto& [path, saved] : player)
            (s.mServerScripts.count(path) ? serverPlayer : personal)[path] = saved;
        const double now = simulationTime();
        // the capture time is part of the blob: compare without it
        const std::string localBlob = encode(personal, now), serverBlob = encode(serverPlayer, now),
                          globalBlob = encode(global, now);
        auto body = [](const std::string& b) { return b.size() > 12 ? b.substr(12) : b; };
        bool changed = false;
        if (body(localBlob) != body(s.mLastLocal))
        {
            writeLocal(localBlob);
            s.mLastLocal = localBlob;
            changed = true;
        }
        if (body(serverBlob) != body(s.mLastServerPlayer))
        {
            sendToServer("player", serverBlob, serverPlayer);
            s.mLastServerPlayer = serverBlob;
            changed = true;
        }
        if (s.mHost && body(globalBlob) != body(s.mLastGlobal))
        {
            sendToServer("global", globalBlob, global);
            s.mLastGlobal = globalBlob;
            changed = true;
        }
        if (changed)
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO,
                "[LUASTATE] saved: %u personal script(s) (%u bytes), %u server player script(s), %s",
                static_cast<unsigned>(personal.size()), static_cast<unsigned>(localBlob.size()),
                static_cast<unsigned>(serverPlayer.size()),
                s.mHost ? ("global " + std::to_string(global.size()) + " script(s) sent").c_str()
                        : "global not sent (not the host)");
    }
}

void mwmp::LuaState::synchronizedUpdate(MWLua::LuaManager& lua)
{
    State& s = state();
    const bool online = Main::isInitialized() && Main::isConnected() && Main::get().getLocalPlayer()->isLoggedIn();
    struct HoldGuard
    {
        ~HoldGuard() { refreshHold(); } // state restored or not, at the end of this frame's step
    } holdGuard;
    if (!online || lua.mPlayer.isEmpty() || !lua.mGlobalScriptsStarted)
        return;
    listen();
    const Clock::time_point now = Clock::now();
    switch (s.mStep)
    {
        case Step::Offline:
        {
            const unsigned seq = s.mSeq;
            s = State();
            s.mSeq = seq;
            s.mListening = true;
            s.mStep = Step::Requested;
            s.mRequestTime = now;
            CoopChannel::send(Channel, "get");
            break;
        }
        case Step::Requested:
            if (s.mRequestTime == Clock::time_point())
                prepareRestore(lua, true);
            else if (std::chrono::duration<double>(now - s.mRequestTime).count() > AnswerTimeoutSec)
                prepareRestore(lua, false);
            break;
        case Step::Restoring:
            break;
        case Step::Running:
        {
            if (now < s.mNextCapture && s.mPendingResets.empty())
                break;
            s.mNextCapture = now + std::chrono::milliseconds(static_cast<long long>(s.mPeriodSec * 1000));
            auto* playerScripts = dynamic_cast<MWLua::PlayerScripts*>(lua.mPlayer.getRefData().getLuaScripts());
            ESM::LuaScripts playerData, globalData;
            if (playerScripts)
                playerScripts->save(playerData);
            lua.mGlobalScripts.save(globalData);
            const LuaUtil::ScriptsConfiguration& cfg = lua.mConfiguration;
            capture(toMap(cfg, playerData), toMap(cfg, globalData));
            break;
        }
    }
}

void mwmp::LuaState::beforeReload(
    MWLua::LuaManager& lua, ESM::LuaScripts& global, std::unordered_map<ESM::RefNum, ESM::LuaScripts>& local)
{
    State& s = state();
    if (s.mStep != Step::Restoring)
        return;
    const LuaUtil::ScriptsConfiguration& cfg = lua.mConfiguration;
    int players = 0;
    auto it = lua.mPlayer.isEmpty() ? local.end() : local.find(lua.mPlayer.getCellRef().getRefNum());
    if (it != local.end())
        players = merge(cfg, it->second, s.mRestorePlayer, s.mRestorePlayerTime);
    const int globals = merge(cfg, global, s.mRestoreGlobal, s.mRestoreGlobalTime);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[LUASTATE] restored %d player / %d global script(s) (host=%d)", players,
        globals, s.mHost ? 1 : 0);
    s.mRestorePlayer.clear();
    s.mRestoreGlobal.clear();
    s.mStep = Step::Running;
    s.mNextCapture = Clock::now() + std::chrono::milliseconds(static_cast<long long>(s.mPeriodSec * 1000));
    setHold(false); // the reloaded scripts run from this frame on
}

bool mwmp::LuaState::holdUpdates()
{
    return sHold.load();
}

bool mwmp::LuaState::holdFrame()
{
    return refreshHold();
}

std::string mwmp::LuaState::finalCapture(MWLua::LuaManager& lua)
{
    // last capture of the personal state when leaving the server (return to the browser, quit). Local
    // only (decision): nothing is sent, the connection may already be closed. Only once the state was
    // restored, otherwise an empty state would overwrite the file
    State& s = state();
    if (s.mStep != Step::Running)
        return "skipped (state not restored)";
    if (lua.mPlayer.isEmpty())
        return "skipped (no player)";
    auto* playerScripts = dynamic_cast<MWLua::PlayerScripts*>(lua.mPlayer.getRefData().getLuaScripts());
    ESM::LuaScripts playerData;
    if (playerScripts)
        playerScripts->save(playerData);
    SavedMap player = toMap(lua.mConfiguration, playerData), global;
    applyResets(player, global);
    SavedMap personal;
    for (const auto& [path, saved] : player)
    {
        if (!s.mServerScripts.count(path))
            personal[path] = saved;
    }
    const std::string localBlob = encode(personal, simulationTime());
    auto body = [](const std::string& b) { return b.size() > 12 ? b.substr(12) : b; };
    const std::string count = std::to_string(personal.size()) + " personal script(s)";
    if (body(localBlob) == body(s.mLastLocal))
        return count + " unchanged";
    writeLocal(localBlob);
    s.mLastLocal = localBlob;
    return count + " written";
}

void mwmp::LuaState::reset()
{
    State& s = state();
    const bool listening = s.mListening;
    s = State();
    s.mListening = listening;
    setHold(false);
}
