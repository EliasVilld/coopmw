#include "ScriptErrors.hpp"

#include <algorithm>
#include <chrono>
#include <regex>
#include <unordered_map>

#include <components/openmw-mp/TimedLog.hpp>

#include "Networking.hpp"

namespace
{
    using Clock = std::chrono::steady_clock;

    struct Seen
    {
        Clock::time_point logged;
        unsigned int skipped = 0;
    };

    constexpr std::chrono::seconds repeatPeriod(60);
    constexpr std::size_t maxSeen = 256;

    std::unordered_map<std::string, Seen> seenErrors;

    // "script.lua:12:" when the message starts with it (the text after it may change every time)
    std::string getLocation(const std::string& firstLine)
    {
        static const std::regex location("^.*?:[0-9]+:");
        std::smatch match;
        return std::regex_search(firstLine, match, location) ? match.str() : firstLine;
    }
}

bool ScriptErrors::contain(const std::string& context, const std::string& message)
{
    if (!mwmp::Networking::getPtr()->getScriptErrorIgnoringState())
        return false;

    report(context, message);
    return true;
}

void ScriptErrors::report(const std::string& context, const std::string& message)
{
    const std::size_t lineEnd = (std::min)(message.find('\n'), message.size());
    const std::string firstLine = message.substr(0, lineEnd);
    const std::string key = context + '\n' + getLocation(firstLine) + message.substr(lineEnd); // with the stack
    const auto now = Clock::now();

    auto it = seenErrors.find(key);

    if (it == seenErrors.end())
    {
        if (seenErrors.size() >= maxSeen)
            seenErrors.clear();

        seenErrors[key].logged = now;
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "Script error in %s: %s", context.c_str(), message.c_str());
        return;
    }

    ++it->second.skipped;

    if (now - it->second.logged < repeatPeriod)
        return;

    LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "Script error in %s, %u more since the last report: %s", context.c_str(),
        it->second.skipped, firstLine.c_str());
    it->second.logged = now;
    it->second.skipped = 0;
}
