#include "ScriptLocalSync.hpp"

#include <cmath>
#include <utility>

#include <components/openmw-mp/Base/BaseObject.hpp>

#include "../mwworld/ptr.hpp"

#include "Main.hpp"
#include "Networking.hpp"
#include "ObjectList.hpp"
#include "ScriptOrigin.hpp"

void mwmp::ScriptLocalSync::change(char variableType, int index, double oldValue, double newValue)
{
    const auto [it, inserted] = mChanges.try_emplace({ variableType, index }, Change{ oldValue, newValue });
    if (!inserted)
        it->second.newValue = newValue;
}

void mwmp::ScriptLocalSync::send(const MWWorld::Ptr& ptr, unsigned short contextType, const std::string& scriptName)
{
    const std::map<std::pair<char, int>, Change> changes = std::exchange(mChanges, {});
    if (changes.empty() || ptr.isEmpty() || !ptr.isInCell())
        return;

    ObjectList* objectList = Main::get().getNetworking()->getObjectList();
    objectList->reset();
    objectList->packetOrigin = ScriptOrigin::fromContextType(contextType);
    objectList->originClientScript = scriptName;

    for (const auto& [variable, change] : changes)
    {
        const auto [type, index] = variable;
        if (type == VARIABLE_TYPE::FLOAT)
        {
            // Timers: only once per unit
            if (std::floor(change.oldValue) != std::floor(change.newValue))
                objectList->addClientScriptLocal(ptr, index, static_cast<float>(change.newValue));
        }
        else if (change.oldValue != change.newValue)
            objectList->addClientScriptLocal(
                ptr, index, static_cast<int>(change.newValue), static_cast<VARIABLE_TYPE>(type));
    }

    if (!objectList->baseObjects.empty())
        objectList->sendClientScriptLocal();
}
