#ifndef OPENMW_SCRIPTERRORS_HPP
#define OPENMW_SCRIPTERRORS_HPP

#include <string>

// Errors of server scripts, contained when the "ignoreScriptErrors" option is on
namespace ScriptErrors
{
    // Logs the error and returns true when script errors are contained; returns false when they stop the server
    bool contain(const std::string& context, const std::string& message);

    // Logs an error with its stack. The same one (context, script, line and stack) coming back is only counted, the count
    // being logged once a minute at most
    void report(const std::string& context, const std::string& message);
}

#endif
