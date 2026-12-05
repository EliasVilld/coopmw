#ifndef COMPONENTS_LUA_ACTIVESCRIPT_H
#define COMPONENTS_LUA_ACTIVESCRIPT_H

namespace LuaUtil
{
    class ScriptsContainer;

    // tes3mp addition (coop 0.52): the script whose Lua code runs on this thread (handler, timer, callback), kept
    // even when the profiler is off, so that a write made by Lua can be traced back to the mod that made it
    struct ActiveScript
    {
        ScriptsContainer* mContainer = nullptr;
        int mIndex = -1; // index in LuaUtil::ScriptsConfiguration
    };

    inline ActiveScript& activeScript()
    {
        thread_local ActiveScript active;
        return active;
    }

    // Sets the active script for its lifetime
    class ActiveScriptScope
    {
    public:
        ActiveScriptScope(ScriptsContainer* container, int index)
            : mPrevious(activeScript())
        {
            activeScript() = { container, index };
        }
        ~ActiveScriptScope() { activeScript() = mPrevious; }
        ActiveScriptScope(const ActiveScriptScope&) = delete;
        ActiveScriptScope& operator=(const ActiveScriptScope&) = delete;

    private:
        ActiveScript mPrevious;
    };
}

#endif // COMPONENTS_LUA_ACTIVESCRIPT_H
