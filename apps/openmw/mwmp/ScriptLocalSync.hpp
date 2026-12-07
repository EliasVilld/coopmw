#ifndef OPENMW_SCRIPTLOCALSYNC_HPP
#define OPENMW_SCRIPTLOCALSYNC_HPP

#include <map>
#include <string>
#include <utility>

namespace MWWorld
{
    class Ptr;
}

namespace mwmp
{
    // Local variables changed by one run of a script synchronized by the server. They are sent together once the script
    // has run: a variable set then reset in the same run is not sent, otherwise the other clients could run their own
    // copy of the script in between and carry out the same quest stage again.
    class ScriptLocalSync
    {
    public:
        void change(char variableType, int index, double oldValue, double newValue);
        void send(const MWWorld::Ptr& ptr, unsigned short contextType, const std::string& scriptName);

    private:
        struct Change
        {
            double oldValue;
            double newValue;
        };

        std::map<std::pair<char, int>, Change> mChanges;
    };
}

#endif
