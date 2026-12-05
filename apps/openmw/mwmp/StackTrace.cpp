#include "StackTrace.hpp"

#if defined(_MSC_VER) && defined(_M_X64)

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <DbgHelp.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <exception>
#include <mutex>
#include <sstream>
#include <string>
#include <string_view>

#include <components/openmw-mp/TimedLog.hpp>

namespace
{
    // Layout of the data MSVC passes with a C++ exception (x64: offsets relative to the module of the thrower)
    constexpr DWORD sCppExceptionCode = 0xE06D7363;
    constexpr ULONG_PTR sCppExceptionMagic = 0x19930520;

    struct ThrowInfo
    {
        unsigned int attributes;
        int unwind;
        int forwardCompat;
        int catchableTypeArray;
    };

    struct CatchableTypeArray
    {
        int count;
        int types[1];
    };

    struct CatchableType
    {
        unsigned int properties;
        int type;
        int memberDisplacement;
        int vbtableDisplacement;
        int vbaseDisplacement;
        int size;
        int copyFunction;
    };

    struct TypeDescriptor
    {
        const void* vftable;
        void* spare;
        char name[1];
    };

    constexpr std::string_view sMessage = "RefId is not a string";
    constexpr int sMaxTraces = 20;
    constexpr USHORT sMaxFrames = 32;

    std::atomic<int> sTraces{ 0 };
    std::mutex sMutex;
    PVOID sHandler = nullptr;

    // The std::exception inside the thrown object, or nullptr
    const std::exception* thrownException(const EXCEPTION_RECORD& record)
    {
        if (record.ExceptionCode != sCppExceptionCode || record.NumberParameters < 4
            || record.ExceptionInformation[0] != sCppExceptionMagic)
            return nullptr;
        auto* object = reinterpret_cast<char*>(record.ExceptionInformation[1]);
        const auto* throwInfo = reinterpret_cast<const ThrowInfo*>(record.ExceptionInformation[2]);
        const auto base = static_cast<std::uintptr_t>(record.ExceptionInformation[3]);
        if (object == nullptr || throwInfo == nullptr || base == 0 || throwInfo->catchableTypeArray == 0)
            return nullptr;
        const auto* types = reinterpret_cast<const CatchableTypeArray*>(base + throwInfo->catchableTypeArray);
        for (int i = 0; i < types->count; ++i)
        {
            const auto* type = reinterpret_cast<const CatchableType*>(base + types->types[i]);
            const auto* descriptor = reinterpret_cast<const TypeDescriptor*>(base + type->type);
            // A virtual base would need the vbtable: std::exception is never one in the standard library
            if (std::strcmp(descriptor->name, ".?AVexception@std@@") == 0 && type->vbtableDisplacement < 0)
                return reinterpret_cast<const std::exception*>(object + type->memberDisplacement);
        }
        return nullptr;
    }

    std::string stackTrace()
    {
        using SymInitializeFn = BOOL(WINAPI*)(HANDLE, PCSTR, BOOL);
        using SymFromAddrFn = BOOL(WINAPI*)(HANDLE, DWORD64, PDWORD64, PSYMBOL_INFO);
        using SymGetLineFromAddr64Fn = BOOL(WINAPI*)(HANDLE, DWORD64, PDWORD, PIMAGEHLP_LINE64);
        static HMODULE dbghelp = nullptr;
        static SymFromAddrFn symFromAddr = nullptr;
        static SymGetLineFromAddr64Fn symGetLine = nullptr;
        HANDLE process = GetCurrentProcess();
        if (!dbghelp)
        {
            dbghelp = LoadLibraryA("dbghelp.dll");
            if (!dbghelp)
                return {};
            auto symInitialize = reinterpret_cast<SymInitializeFn>(GetProcAddress(dbghelp, "SymInitialize"));
            symFromAddr = reinterpret_cast<SymFromAddrFn>(GetProcAddress(dbghelp, "SymFromAddr"));
            symGetLine = reinterpret_cast<SymGetLineFromAddr64Fn>(GetProcAddress(dbghelp, "SymGetLineFromAddr64"));
            if (!symInitialize || !symFromAddr || !symInitialize(process, nullptr, TRUE))
                symFromAddr = nullptr;
        }
        if (!symFromAddr)
            return {};
        void* frames[sMaxFrames];
        const USHORT count = CaptureStackBackTrace(0, sMaxFrames, frames, nullptr);
        std::ostringstream out;
        alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 256];
        for (USHORT i = 0; i < count; ++i)
        {
            auto* symbol = reinterpret_cast<SYMBOL_INFO*>(buffer);
            symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
            symbol->MaxNameLen = 255;
            const DWORD64 address = reinterpret_cast<DWORD64>(frames[i]);
            out << "\n    #" << i << ' ';
            if (symFromAddr(process, address, nullptr, symbol))
                out << symbol->Name;
            else
                out << frames[i];
            IMAGEHLP_LINE64 line{};
            line.SizeOfStruct = sizeof(line);
            DWORD displacement = 0;
            if (symGetLine && symGetLine(process, address, &displacement, &line))
                out << " (" << line.FileName << ':' << line.LineNumber << ')';
        }
        return out.str();
    }

    LONG CALLBACK onException(EXCEPTION_POINTERS* info)
    {
        if (info == nullptr || info->ExceptionRecord == nullptr || sTraces.load() >= sMaxTraces)
            return EXCEPTION_CONTINUE_SEARCH;
        const std::exception* exception = thrownException(*info->ExceptionRecord);
        if (exception == nullptr)
            return EXCEPTION_CONTINUE_SEARCH;
        const std::string_view what = exception->what();
        if (what.substr(0, sMessage.size()) != sMessage)
            return EXCEPTION_CONTINUE_SEARCH;
        if (sTraces.fetch_add(1) >= sMaxTraces)
            return EXCEPTION_CONTINUE_SEARCH;
        std::lock_guard<std::mutex> lock(sMutex);
        const std::string trace = stackTrace();
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "%.*s, thrown from:%s", static_cast<int>(what.size()), what.data(),
            trace.empty() ? " (no symbols)" : trace.c_str());
        return EXCEPTION_CONTINUE_SEARCH;
    }
}

void mwmp::setRefIdStackTraces(bool enabled)
{
    std::lock_guard<std::mutex> lock(sMutex);
    if (enabled && sHandler == nullptr)
        sHandler = AddVectoredExceptionHandler(0, onException);
    else if (!enabled && sHandler != nullptr)
    {
        RemoveVectoredExceptionHandler(sHandler);
        sHandler = nullptr;
    }
}

#else

void mwmp::setRefIdStackTraces(bool) {}

#endif
