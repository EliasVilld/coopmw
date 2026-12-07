#include "WorldStartup.hpp"

#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include <components/esm/refid.hpp>
#include <components/openmw-mp/TimedLog.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/scriptmanager.hpp"

#include "../mwscript/globalscripts.hpp"

#include "CoopChannel.hpp"

namespace
{
    // A script started by another one may only run in the next pass
    constexpr int sPassesUntilDone = 3;

    std::optional<std::vector<ESM::RefId>> sRequested;
    int sPassesLeft = 0;

    void onReceived(const std::string& sender, const std::string& payload)
    {
        if (!sender.empty()) // only the server asks
            return;
        std::vector<ESM::RefId> names;
        std::istringstream lines(payload);
        for (std::string line; std::getline(lines, line);)
            if (!line.empty())
                names.push_back(ESM::RefId::stringRefId(line));
        sRequested = std::move(names);
    }

    const bool registered = [] {
        mwmp::CoopChannel::addListener(mwmp::WorldStartup::Channel, onReceived);
        return true;
    }();
}

void mwmp::WorldStartup::onGlobalScriptsRun()
{
    if (sRequested)
    {
        // What the scripts do is only sent by a logged in player
        if (!CoopChannel::isOpen())
            return;
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Running the startup scripts of the new world");
        MWBase::Environment::get().getScriptManager()->getGlobalScripts().restartStartup(*sRequested);
        sRequested.reset();
        sPassesLeft = sPassesUntilDone;
    }
    else if (sPassesLeft > 0 && --sPassesLeft == 0)
        CoopChannel::send(Channel, "done");
}

void mwmp::WorldStartup::reset()
{
    sRequested.reset();
    sPassesLeft = 0;
}
