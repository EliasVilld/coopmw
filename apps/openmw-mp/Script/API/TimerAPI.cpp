#include "TimerAPI.hpp"

#include <chrono>

#include <iostream>

#include <Script/ScriptErrors.hpp>

using namespace mwmp;

Timer::Timer(ScriptFunc callback, long msec, const std::string& def, std::vector<boost::any> args) : ScriptFunction(callback, 'v', def)
{
    targetMsec = msec;
    this->args = args;
    isEnded = true;
}

#if defined(ENABLE_LUA)
Timer::Timer(lua_State *lua, ScriptFuncLua callback, long msec, const std::string& def, std::vector<boost::any> args): ScriptFunction(callback, lua, 'v', def)
{
    targetMsec = msec;
    this->args = args;
    isEnded = true;
}
#endif

void Timer::Tick()
{
    if (isEnded)
        return;

    const auto duration = std::chrono::system_clock::now().time_since_epoch();
    const auto time = std::chrono::duration_cast<std::chrono::milliseconds>(duration).count();

    if (time - startTime >= targetMsec)
    {
        isEnded = true;

        std::string context = "a timer";
#if defined(ENABLE_LUA)
        if (script_type == SCRIPT_LUA)
            context = "timer " + fLua.name;
#endif

        // A timer that fails is stopped, unless its function has already restarted it
        try
        {
            Call(args);
        }
        catch (const std::exception& e)
        {
            if (!ScriptErrors::contain(context, e.what()))
                throw;
        }
    }
}

bool Timer::IsEnded()
{
    return isEnded;
}

void Timer::Stop()
{
    isEnded = true;
}

void Timer::Restart(int msec)
{
    targetMsec = msec;
    Start();
}

void Timer::Start()
{
    isEnded = false;

    const auto duration = std::chrono::system_clock::now().time_since_epoch();
    const auto msec = std::chrono::duration_cast<std::chrono::milliseconds>(duration).count();
    startTime = msec;
}

int TimerAPI::pointer = 0;
std::map<int, std::shared_ptr<Timer>> TimerAPI::timers;

#if defined(ENABLE_LUA)
int TimerAPI::CreateTimerLua(lua_State *lua, ScriptFuncLua callback, long msec, const std::string& def, std::vector<boost::any> args)
{
    timers[pointer] = std::make_shared<Timer>(lua, callback, msec, def, args);
    return pointer++;
}
#endif


int TimerAPI::CreateTimer(ScriptFunc callback, long msec, const std::string &def, std::vector<boost::any> args)
{
    timers[pointer] = std::make_shared<Timer>(callback, msec, def, args);
    return pointer++;
}

void TimerAPI::FreeTimer(int timerid)
{
    if (timers.erase(timerid) == 0)
        std::cerr << "Timer " << timerid << " not found!" << std::endl;
}

void TimerAPI::ResetTimer(int timerid, long msec)
{
    try
    {
        timers.at(timerid)->Restart(msec);
    }
    catch(...)
    {
        std::cerr << "Timer " << timerid << " not found!" << std::endl;
    }
}

void TimerAPI::StartTimer(int timerid)
{
    try
    {
        timers.at(timerid)->Start();
    }
    catch(...)
    {
        std::cerr << "Timer " << timerid << " not found!" << std::endl;
    }
}

void TimerAPI::StopTimer(int timerid)
{
    try
    {
        timers.at(timerid)->Stop();
    }
    catch(...)
    {
        std::cerr << "Timer " << timerid << " not found!" << std::endl;
    }
}

bool TimerAPI::IsTimerElapsed(int timerid)
{
    bool ret = false;
    try
    {
        ret = timers.at(timerid)->IsEnded();
    }
    catch(...)
    {
        std::cerr << "Timer " << timerid << " not found!" << std::endl;
    }
    return ret;
}

void TimerAPI::Terminate()
{
    timers.clear();
}

void TimerAPI::Tick()
{
    // The scripts create and free timers meanwhile, even the one that runs
    std::vector<std::pair<int, std::weak_ptr<Timer>>> current(timers.begin(), timers.end());
    for (const auto &[id, weak] : current)
    {
        if (const std::shared_ptr<Timer> timer = weak.lock())
            timer->Tick();
    }
}
