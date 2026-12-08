#ifndef OPENMW_FINECLOCK_HPP
#define OPENMW_FINECLOCK_HPP

namespace mwmp
{
    // While it lives, the clock of Windows ticks every millisecond: without it, a pause of 1 ms lasts up to 15.6 ms,
    // which each message of the players waits for. Given back when it ends
    class FineClock
    {
    public:
        FineClock();
        ~FineClock();
        FineClock(const FineClock &) = delete;
        FineClock &operator=(const FineClock &) = delete;
    };
}

#endif //OPENMW_FINECLOCK_HPP
