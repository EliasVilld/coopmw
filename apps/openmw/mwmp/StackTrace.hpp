#ifndef OPENMW_MWMP_STACKTRACE_HPP
#define OPENMW_MWMP_STACKTRACE_HPP

namespace mwmp
{
    /*
        tes3mp addition (coop 0.52): diagnostic of "RefId is not a string" (components/esm/refid.cpp).

        That exception is caught far from where it is thrown ("Error in frame"), which does not tell what threw it.
        When enabled, the call stack of the throw is written to the log, at the moment the exception is raised.
        Windows builds made with MSVC only (a vectored exception handler reads the C++ exception being thrown, so
        the OpenMW component stays untouched); elsewhere this does nothing. Resolving symbols is slow: only the
        first occurrences are written.
    */
    void setRefIdStackTraces(bool enabled);
}

#endif
