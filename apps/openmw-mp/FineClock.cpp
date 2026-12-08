#include "FineClock.hpp"

#ifdef _WIN32
#include <windows.h>
#include <timeapi.h>
#endif

mwmp::FineClock::FineClock()
{
#ifdef _WIN32
    timeBeginPeriod(1);
#endif
}

mwmp::FineClock::~FineClock()
{
#ifdef _WIN32
    timeEndPeriod(1);
#endif
}
