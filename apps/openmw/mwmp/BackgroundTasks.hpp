#ifndef OPENMW_MWMP_BACKGROUNDTASKS_HPP
#define OPENMW_MWMP_BACKGROUNDTASKS_HPP

#include <functional>

namespace mwmp::BackgroundTasks
{
    // Questions asked to the servers (list, pings, details), each in its own thread, so that nothing waits for their
    // answer. A task owns a share of what it writes, never a window: it may end after the one that started it.
    void run(std::function<void()> task);

    // The game is closing: a task stops waiting for its answer
    bool isStopping();

    // Asks every task to stop and waits for them, 3 s at most (a host name being looked up cannot be interrupted)
    void stop();
}

#endif
