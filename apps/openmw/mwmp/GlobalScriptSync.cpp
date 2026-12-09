#include "GlobalScriptSync.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <components/compiler/locals.hpp>
#include <components/esm/formid.hpp>
#include <components/esm/refid.hpp>
#include <components/esm3/loadscpt.hpp>
#include <components/esm3/loadsscr.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/openmw-mp/TimedLog.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/scriptmanager.hpp"
#include "../mwbase/world.hpp"

#include "../mwscript/globalscripts.hpp"
#include "../mwscript/interpretercontext.hpp"

#include "../mwworld/cellstore.hpp"
#include "../mwworld/esmstore.hpp"

#include "CellController.hpp"
#include "CoopChannel.hpp"
#include "DedicatedPlayer.hpp"
#include "Main.hpp"
#include "PlayerRegistry.hpp"

// Messages: fields separated by tabs. A variable is "<type><name>=<value>", with the type s, l or f.
//   client: start  <script> <p|w> <target> <every variable>   the script was started here (p personal, w shared)
//           set    <script> <p|w> <changed variables>
//           stop   <script> <p|w> <changed variables>
//           refuse <script>                                   asked to run a script that this client does not have
//   server: begin  <w|p> <excluded,...> <personal globals,...>
//                                                             once in the game; p: every script is personal
//           state  <script> <p|w> <running 0|1> <run here 0|1> <target> <every variable>
//           set    <script> <changed variables>
namespace
{
    using Clock = std::chrono::steady_clock;

    // Journal, variables and place of the player come through other network channels: what the server gives to run only
    // runs once they are there
    constexpr std::chrono::seconds sHoldTime(3);

    // Messages of a script: at once as long as they are rare, so that a stage that has been carried out is known to
    // the server; one by second for a script that changes at every frame
    constexpr float sMaxBurst = 5.f;
    constexpr std::chrono::seconds sFloatPeriod(1);

    struct Entry
    {
        bool mPersonal = false;
        bool mRunsHere = false;
        bool mStarted = false; // started here, not told to the server yet

        // What the server knows
        bool mRunning = false;
        std::vector<Interpreter::Type_Short> mShorts;
        std::vector<Interpreter::Type_Integer> mLongs;
        std::vector<Interpreter::Type_Float> mFloats;

        Clock::time_point mHeldUntil;
        Clock::time_point mLastSent;
        float mBurst = sMaxBurst;
    };

    std::map<ESM::RefId, Entry> sEntries;
    std::vector<std::string> sReceived;
    std::set<std::string> sExcluded;
    std::set<std::string> sPersonalGlobals;
    bool sReady = false;
    bool sAllPersonal = false;

    MWScript::GlobalScripts& globalScripts()
    {
        return MWBase::Environment::get().getScriptManager()->getGlobalScripts();
    }

    const ESM::Script* findRecord(const ESM::RefId& script)
    {
        return MWBase::Environment::get().getESMStore()->get<ESM::Script>().search(script);
    }

    MWScript::GlobalScriptDesc* findDesc(const ESM::RefId& script)
    {
        const auto& scripts = globalScripts().getScripts();
        const auto it = scripts.find(script);
        return it == scripts.end() ? nullptr : it->second.get();
    }

    std::vector<std::string> split(std::string_view text, char separator)
    {
        std::vector<std::string> result;
        while (true)
        {
            const std::size_t end = text.find(separator);
            result.emplace_back(text.substr(0, end));
            if (end == std::string_view::npos)
                return result;
            text.remove_prefix(end + 1);
        }
    }

    bool isPersonalFunction(std::string_view word)
    {
        static const std::set<std::string_view> functions = { "addtopic", "becomewerewolf", "disablelevitation",
            "disableteleporting", "enablelevitation", "enablerest", "enableteleporting", "fadein", "fadeout", "fadeto",
            "getbuttonpressed", "getpccrimelevel", "getpcfacrep", "getpcinjail", "getpcjumping", "getpcrunning",
            "getpcsleep", "getpcsneaking", "getpctraveling", "getwerewolfkills", "gotojail", "modpccrimelevel",
            "modpcfacrep", "payfine", "payfinethief", "pcclearexpelled", "pcexpell", "pcexpelled", "pcforce1stperson",
            "pcforce3rdperson", "pcget3rdperson", "pcjoinfaction", "pclowerrank", "pcraiserank", "placeatpc",
            "placeitematpc", "playbink", "setpccrimelevel", "setpcfacrep", "undowerewolf", "wakeuppc" };
        if (functions.contains(word))
            return true;
        for (std::string_view prefix : { "disableplayer", "enableplayer", "disablevanity", "enablevanity" })
            if (word.starts_with(prefix))
                return true;
        return word.ends_with("menu") && (word.starts_with("enable") || word.starts_with("show"));
    }

    // Does the script act on the player themselves, or read what is theirs? It then names them ("player->"), uses a
    // function about the player, or sets a global variable that the server keeps for each player. GetPCCell and GetPCRank
    // do not count: waits use them, about a place or a faction that the players share.
    bool isPersonal(const std::string& source)
    {
        const std::string text = Misc::StringUtils::lowerCase(source);
        const auto isWordChar = [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || (c & 0x80);
        };

        std::string previous;
        for (std::size_t i = 0; i < text.size();)
        {
            if (text[i] == ';')
            {
                i = std::min(text.find('\n', i), text.size());
                continue;
            }

            std::string word;
            const bool quoted = text[i] == '"';
            if (quoted)
            {
                const std::size_t end = std::min(text.find_first_of("\"\n", i + 1), text.size());
                word = text.substr(i + 1, end - i - 1);
                i = std::min(end + 1, text.size());
            }
            else if (isWordChar(text[i]))
            {
                const std::size_t begin = i;
                while (i < text.size() && isWordChar(text[i]))
                    ++i;
                word = text.substr(begin, i - begin);
            }
            else
            {
                ++i;
                continue;
            }

            const std::size_t next = std::min(text.find_first_not_of(" \t", i), text.size());
            const bool isReference = text.compare(next, 2, "->") == 0;
            if (isReference && word == "player")
                return true;
            if (previous == "set" && sPersonalGlobals.contains(word))
                return true;
            if (!quoted && !isReference && isPersonalFunction(word))
                return true;
            previous = quoted ? std::string() : word;
        }
        return false;
    }

    template <class T>
    bool isSame(T left, T right)
    {
        return left == right || (left != left && right != right); // not a number
    }

    template <class T>
    void appendVariables(std::string& out, const ESM::RefId& script, char type, const std::vector<T>& values,
        const std::vector<T>* known = nullptr)
    {
        const std::vector<std::string>& names
            = MWBase::Environment::get().getScriptManager()->getLocals(script).get(type);
        for (std::size_t i = 0; i < std::min(values.size(), names.size()); ++i)
        {
            if (known && i < known->size() && isSame((*known)[i], values[i]))
                continue;
            char buffer[64];
            const auto end = std::to_chars(std::begin(buffer), std::end(buffer), values[i]).ptr;
            out += '\t';
            out += type;
            out += Misc::StringUtils::lowerCase(names[i]);
            out += '=';
            out.append(buffer, end);
        }
    }

    template <class T>
    bool setVariable(std::vector<T>& values, int index, double value)
    {
        if (index < 0 || static_cast<std::size_t>(index) >= values.size())
            return false;
        if constexpr (std::is_floating_point_v<T>)
            values[index] = static_cast<T>(value);
        else
            values[index] = std::isfinite(value) ? static_cast<T>(static_cast<long long>(value)) : T(0);
        return true;
    }

    // Takes variables received from the server, which are not to be sent back
    void readVariables(const ESM::RefId& script, MWScript::Locals& locals, const std::vector<std::string>& fields,
        std::size_t first)
    {
        for (std::size_t i = first; i < fields.size(); ++i)
        {
            const std::string& field = fields[i];
            const std::size_t equal = field.find('=');
            if (equal == std::string::npos || equal < 2)
                continue;
            double value = 0;
            const char* const end = field.data() + field.size();
            if (std::from_chars(field.data() + equal + 1, end, value).ec != std::errc())
                continue;

            const char type = field[0];
            if (type != 's' && type != 'l' && type != 'f')
                continue;
            const int index = MWBase::Environment::get().getScriptManager()->getLocals(script).searchIndex(
                type, std::string_view(field).substr(1, equal - 1));
            Entry& entry = sEntries[script];
            if (type == 's' && setVariable(locals.mShorts, index, value))
                setVariable(entry.mShorts, index, value);
            else if (type == 'l' && setVariable(locals.mLongs, index, value))
                setVariable(entry.mLongs, index, value);
            else if (type == 'f' && setVariable(locals.mFloats, index, value))
                setVariable(entry.mFloats, index, value);
        }
    }

    void remember(Entry& entry, const MWScript::GlobalScriptDesc& desc)
    {
        entry.mRunning = desc.mRunning;
        entry.mShorts = desc.mLocals.mShorts;
        entry.mLongs = desc.mLocals.mLongs;
        entry.mFloats = desc.mLocals.mFloats;
    }

    std::string nameOf(const ESM::RefId& script)
    {
        return Misc::StringUtils::lowerCase(script.getRefIdString());
    }

    void applyState(const std::vector<std::string>& fields)
    {
        if (fields.size() < 6 || fields[1].empty())
            return;
        const ESM::RefId script = ESM::RefId::stringRefId(fields[1]);
        const bool running = fields[3] == "1";
        const bool runsHere = fields[4] == "1";
        const std::string& target = fields[5];

        if (findRecord(script) == nullptr)
        {
            if (runsHere)
                mwmp::CoopChannel::send(mwmp::GlobalScriptSync::Channel, "refuse\t" + fields[1]);
            return;
        }

        globalScripts().getLocals(script); // adds the script, stopped, when it is not there
        MWScript::GlobalScriptDesc* desc = findDesc(script);
        if (desc == nullptr)
            return;

        if (running && !desc->mRunning)
            desc->mTarget = std::make_pair(ESM::RefNum(), ESM::RefId::stringRefId(target));
        desc->mRunning = running;

        Entry& entry = sEntries[script];
        entry.mPersonal = fields[2] == "p";
        entry.mStarted = false;
        if (runsHere && running && !entry.mRunsHere)
        {
            entry.mHeldUntil = Clock::now() + sHoldTime;
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[GLOBALSCRIPT] %s is now run here", fields[1].c_str());
        }
        entry.mRunsHere = runsHere;
        remember(entry, *desc);
        readVariables(script, desc->mLocals, fields, 6);
    }

    void applySet(const std::vector<std::string>& fields)
    {
        if (fields.size() < 3)
            return;
        const ESM::RefId script = ESM::RefId::stringRefId(fields[1]);
        MWScript::GlobalScriptDesc* desc = findDesc(script);
        if (desc != nullptr && sEntries.contains(script))
            readVariables(script, desc->mLocals, fields, 2);
    }

    void applyBegin(const std::vector<std::string>& fields)
    {
        if (fields.size() < 4)
            return;
        // What was started since the login is still to be told
        std::erase_if(sEntries, [](const auto& item) { return !item.second.mStarted; });
        sAllPersonal = fields[1] == "p";
        sExcluded.clear();
        sPersonalGlobals.clear();
        for (const std::string& name : split(fields[2], ','))
            sExcluded.insert(Misc::StringUtils::lowerCase(name));
        for (const std::string& name : split(fields[3], ','))
            sPersonalGlobals.insert(Misc::StringUtils::lowerCase(name));
        sReady = true;
    }

    void applyReceived()
    {
        for (const std::string& message : std::exchange(sReceived, {}))
        {
            const std::vector<std::string> fields = split(message, '\t');
            if (fields[0] == "begin")
                applyBegin(fields);
            else if (fields[0] == "state")
                applyState(fields);
            else if (fields[0] == "set")
                applySet(fields);
        }
    }

    // Returns false when the script is not worth keeping
    bool sendStart(const ESM::RefId& script, Entry& entry, const MWScript::GlobalScriptDesc& desc)
    {
        entry.mStarted = false;
        const ESM::RefId target = desc.getId();
        std::string variables;
        appendVariables(variables, script, 's', desc.mLocals.mShorts);
        appendVariables(variables, script, 'l', desc.mLocals.mLongs);
        appendVariables(variables, script, 'f', desc.mLocals.mFloats);

        // It has already done all it had to
        if (!desc.mRunning && variables.empty() && !entry.mRunning)
            return false;

        const ESM::Script* record = findRecord(script);
        entry.mPersonal = sAllPersonal || target == "player" || (record != nullptr && isPersonal(record->mScriptText));
        mwmp::CoopChannel::send(mwmp::GlobalScriptSync::Channel,
            "start\t" + nameOf(script) + (entry.mPersonal ? "\tp\t" : "\tw\t")
                + (target.empty() ? std::string() : target.getRefIdString()) + variables);
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[GLOBALSCRIPT] %s started here (%s)", nameOf(script).c_str(),
            entry.mPersonal ? "personal" : "shared");
        remember(entry, desc);
        entry.mRunning = true;
        entry.mLastSent = Clock::now();
        return true;
    }

    void sendChanges(const ESM::RefId& script, Entry& entry, const MWScript::GlobalScriptDesc& desc)
    {
        std::string variables;
        appendVariables(variables, script, 's', desc.mLocals.mShorts, &entry.mShorts);
        appendVariables(variables, script, 'l', desc.mLocals.mLongs, &entry.mLongs);
        const bool onlyFloats = variables.empty();
        appendVariables(variables, script, 'f', desc.mLocals.mFloats, &entry.mFloats);

        const bool stopped = entry.mRunning && !desc.mRunning;
        if (variables.empty() && !stopped)
            return;

        const Clock::time_point now = Clock::now();
        const std::chrono::duration<float> elapsed = now - entry.mLastSent;
        const float burst = std::min(sMaxBurst, entry.mBurst + elapsed.count());
        if (!stopped && (onlyFloats ? elapsed < sFloatPeriod : burst < 1.f))
            return;

        entry.mBurst = std::max(0.f, burst - 1.f);
        entry.mLastSent = now;
        mwmp::CoopChannel::send(mwmp::GlobalScriptSync::Channel,
            (stopped ? "stop\t" : "set\t") + nameOf(script) + (entry.mPersonal ? "\tp" : "\tw") + variables);
        remember(entry, desc);
    }

    void onReceived(const std::string& sender, const std::string& payload)
    {
        if (sender.empty()) // only the server decides
            sReceived.push_back(payload);
    }

    const bool registered = [] {
        mwmp::CoopChannel::addListener(mwmp::GlobalScriptSync::Channel, onReceived);
        return true;
    }();
}

void mwmp::GlobalScriptSync::onStart(const ESM::RefId& script, const Interpreter::Context& context)
{
    if (!CoopChannel::isOpen() || globalScripts().isRunning(script))
        return;

    // Each client runs the startup scripts, and what they start, for itself
    if (const auto* scriptContext = dynamic_cast<const MWScript::InterpreterContext*>(&context);
        scriptContext != nullptr && scriptContext->getContextType() == Interpreter::Context::SCRIPT_GLOBAL
        && !sEntries.contains(ESM::RefId::stringRefId(scriptContext->getCurrentScriptName())))
        return;
    if (script == "main" || sExcluded.contains(nameOf(script)))
        return;
    for (const ESM::StartScript& startup : MWBase::Environment::get().getESMStore()->get<ESM::StartScript>())
        if (startup.mId == script)
            return;

    Entry& entry = sEntries[script];
    entry.mStarted = true;
    entry.mRunsHere = true;
    entry.mHeldUntil = {};
}

bool mwmp::GlobalScriptSync::runsHere(const ESM::RefId& script)
{
    if (sEntries.empty())
        return true;
    const auto it = sEntries.find(script);
    if (it == sEntries.end())
        return true;
    return it->second.mRunsHere && (it->second.mHeldUntil == Clock::time_point() || Clock::now() >= it->second.mHeldUntil);
}

bool mwmp::GlobalScriptSync::isShared(const Interpreter::Context& context)
{
    const auto* scriptContext = dynamic_cast<const MWScript::InterpreterContext*>(&context);
    if (scriptContext == nullptr || scriptContext->getContextType() != Interpreter::Context::SCRIPT_GLOBAL)
        return false;
    const auto it = sEntries.find(ESM::RefId::stringRefId(scriptContext->getCurrentScriptName()));
    return it != sEntries.end() && !it->second.mPersonal && it->second.mRunsHere;
}

void mwmp::GlobalScriptSync::onGlobalScriptsRun()
{
    if (!CoopChannel::isOpen())
        return;

    applyReceived();

    if (!sReady)
        return;

    for (auto it = sEntries.begin(); it != sEntries.end();)
    {
        auto& [script, entry] = *it;
        const MWScript::GlobalScriptDesc* desc = findDesc(script);
        bool keep = desc != nullptr;
        if (keep && entry.mStarted)
            keep = sendStart(script, entry, *desc);
        if (!keep)
        {
            it = sEntries.erase(it);
            continue;
        }
        sendChanges(script, entry, *desc);
        ++it;
    }
}

bool mwmp::GlobalScriptSync::isOtherPlayerInCell(const Interpreter::Context& context, std::string_view cellName)
{
    const auto* scriptContext = dynamic_cast<const MWScript::InterpreterContext*>(&context);
    if (scriptContext == nullptr || scriptContext->getContextType() != Interpreter::Context::SCRIPT_GLOBAL)
        return false;
    const auto it = sEntries.find(ESM::RefId::stringRefId(scriptContext->getCurrentScriptName()));
    if (it == sEntries.end() || it->second.mPersonal)
        return false;

    for (const auto& [guid, player] : PlayerRegistry::getPlayers())
    {
        if (player == nullptr || player->getPtr().isEmpty()) // not in the game yet
            continue;
        const MWWorld::CellStore* cell = Main::get().getCellController()->getCellStore(player->cell);
        if (cell != nullptr
            && Misc::StringUtils::ciCompareLen(
                   cellName, MWBase::Environment::get().getWorld()->getCellName(cell), cellName.length())
                == 0)
            return true;
    }
    return false;
}

void mwmp::GlobalScriptSync::reset()
{
    sEntries.clear();
    sReceived.clear();
    sExcluded.clear();
    sPersonalGlobals.clear();
    sReady = false;
    sAllPersonal = false;
}
