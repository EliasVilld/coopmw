#ifndef TES3MP_HOST_CLI_RUNSERVER_HPP
#define TES3MP_HOST_CLI_RUNSERVER_HPP

#include <functional>

namespace host
{
    // Runs the server found next to this program, with the arguments that follow the first, and runs it again each time
    // it ends with the code of a restart. Returns its last exit code.
    int runServer(int argc, char* argv[], const std::function<void()>& beforeStart);
}

#endif
