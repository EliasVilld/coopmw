#include "BackgroundTasks.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <utility>

#include <components/openmw-mp/TimedLog.hpp>

namespace
{
    struct State
    {
        std::mutex mutex;
        std::condition_variable ended;
        int running = 0;
        std::atomic<bool> stopping{ false };
    };

    State& state()
    {
        // never destroyed: a task that could not be interrupted may end while the program exits
        static State* const instance = new State;
        return *instance;
    }
}

void mwmp::BackgroundTasks::run(std::function<void()> task)
{
    {
        std::lock_guard<std::mutex> lock(state().mutex);
        ++state().running;
    }
    std::thread([task = std::move(task)]() mutable {
        task();
        task = nullptr;
        std::lock_guard<std::mutex> lock(state().mutex);
        --state().running;
        state().ended.notify_all();
    }).detach();
}

bool mwmp::BackgroundTasks::isStopping()
{
    return state().stopping;
}

void mwmp::BackgroundTasks::stop()
{
    state().stopping = true;
    std::unique_lock<std::mutex> lock(state().mutex);
    if (!state().ended.wait_for(lock, std::chrono::seconds(3), [] { return state().running == 0; }))
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "%d background task(s) still running at exit", state().running);
}
