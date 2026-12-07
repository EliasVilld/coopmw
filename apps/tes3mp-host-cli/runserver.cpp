#include "runserver.hpp"

#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>

#include <shellapi.h>
#else
#include <cerrno>
#include <csignal>
#include <cstdlib>

#include <sys/wait.h>
#include <unistd.h>
#endif

namespace
{
    // serverStop.restartCode of the server scripts
    constexpr int restartCode = 75;
    // Tells the server scripts that a restart is possible
    constexpr char restartVariable[] = "TES3MP_RESTARTS";

#ifdef _WIN32
    // As the C run-time of the server reads them
    std::wstring quote(const std::wstring& argument)
    {
        std::wstring result = L"\"";
        std::size_t backslashes = 0;
        for (const wchar_t c : argument)
        {
            if (c == L'"')
                result.append(backslashes + 1, L'\\');
            backslashes = c == L'\\' ? backslashes + 1 : 0;
            result += c;
        }
        result.append(backslashes, L'\\');
        return result + L'"';
    }

    // Ctrl+C is for the server: this program waits for it to end
    BOOL WINAPI ignoreKeyboard(DWORD event)
    {
        return event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT;
    }

    int run(std::wstring commandLine, const std::wstring& program)
    {
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(program.c_str(), commandLine.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process))
        {
            std::cerr << "The server cannot be started: Windows error " << GetLastError() << std::endl;
            return 1;
        }
        CloseHandle(process.hThread);
        WaitForSingleObject(process.hProcess, INFINITE);
        DWORD code = 1;
        GetExitCodeProcess(process.hProcess, &code);
        CloseHandle(process.hProcess);
        return static_cast<int>(code);
    }
#else
    volatile std::sig_atomic_t stopAsked = 0;
    volatile pid_t server = 0;

    // A stop asked by the system is for the server: this program waits for it to end
    void passToServer(int)
    {
        stopAsked = 1;
        if (server > 0)
            kill(server, SIGTERM);
    }

    int run(std::vector<char*>& arguments)
    {
        // Not between the start of the server and the moment its process is known
        sigset_t terminate;
        sigset_t previous;
        sigemptyset(&terminate);
        sigaddset(&terminate, SIGTERM);
        sigprocmask(SIG_BLOCK, &terminate, &previous);
        const pid_t child = stopAsked ? -1 : fork();
        if (child == 0)
        {
            std::signal(SIGINT, SIG_DFL);
            std::signal(SIGTERM, SIG_DFL);
            sigprocmask(SIG_SETMASK, &previous, nullptr);
            execv(arguments[0], arguments.data());
            _exit(127);
        }
        server = child;
        sigprocmask(SIG_SETMASK, &previous, nullptr);
        if (child < 0)
            return stopAsked ? 0 : 1;

        int status = 0;
        pid_t ended;
        do
            ended = waitpid(child, &status, 0);
        while (ended < 0 && errno == EINTR);
        server = 0;
        if (ended != child)
            return 1;
        return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    }
#endif
}

namespace host
{
#ifdef _WIN32
    int runServer(int, char*[], const std::function<void()>& beforeStart)
    {
        int count = 0;
        wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &count);
        std::wstring self(32768, L'\0');
        self.resize(GetModuleFileNameW(nullptr, self.data(), static_cast<DWORD>(self.size())));
        const std::wstring program = (std::filesystem::path(self).parent_path() / L"tes3mp-server.exe").wstring();

        std::wstring commandLine = quote(program);
        for (int i = 2; i < count; ++i)
            commandLine += L' ' + quote(arguments[i]);
        LocalFree(arguments);

        SetConsoleCtrlHandler(ignoreKeyboard, TRUE);
        SetEnvironmentVariableA(restartVariable, "1");
        int code;
        do
        {
            beforeStart();
            code = run(commandLine, program);
        } while (code == restartCode);
        return code;
    }
#else
    int runServer(int argc, char* argv[], const std::function<void()>& beforeStart)
    {
        // Next to this program if its path is known, else in the current folder
        std::error_code error;
        std::filesystem::path self = std::filesystem::read_symlink("/proc/self/exe", error);
        if (error)
            self = std::filesystem::absolute(argv[0]);
        std::string program = (self.parent_path() / "tes3mp-server").string();

        std::vector<char*> arguments{ program.data() };
        arguments.insert(arguments.end(), argv + 2, argv + argc);
        arguments.push_back(nullptr);

        std::signal(SIGINT, SIG_IGN);
        struct sigaction action{};
        action.sa_handler = passToServer;
        sigemptyset(&action.sa_mask);
        sigaction(SIGTERM, &action, nullptr);
        setenv(restartVariable, "1", 1);
        int code;
        do
        {
            beforeStart();
            code = run(arguments);
        } while (code == restartCode && !stopAsked);
        return code;
    }
#endif
}
