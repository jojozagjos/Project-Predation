#include "Engine/Core/CrashLog.h"

#include "Engine/Core/Log.h"

#if defined(_WIN32)
#include <windows.h>

#include <dbghelp.h>

#include <array>
#include <cstdint>
#endif

namespace pred
{
#if defined(_WIN32)
namespace
{
LONG WINAPI WriteDown(EXCEPTION_POINTERS* what)
{
    // Once only, whatever goes wrong while writing it
    static LONG writing = 0;
    if (InterlockedExchange(&writing, 1) != 0)
    {
        return EXCEPTION_EXECUTE_HANDLER;
    }
    const HANDLE process = GetCurrentProcess();
    PRED_LOG_CRITICAL(Engine, "The game stopped: code {:08x} at {}", static_cast<uint32_t>(what->ExceptionRecord->ExceptionCode),
                      static_cast<const void*>(what->ExceptionRecord->ExceptionAddress));
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    SymInitialize(process, nullptr, TRUE);
    CONTEXT context = *what->ContextRecord;
    STACKFRAME64 frame{};
    frame.AddrPC.Offset = context.Rip;
    frame.AddrFrame.Offset = context.Rbp;
    frame.AddrStack.Offset = context.Rsp;
    frame.AddrPC.Mode = frame.AddrFrame.Mode = frame.AddrStack.Mode = AddrModeFlat;
    for (int depth = 0; depth < 32; ++depth)
    {
        if (StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, GetCurrentThread(), &frame, &context, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr) == FALSE ||
            frame.AddrPC.Offset == 0)
        {
            break;
        }
        const DWORD64 at = frame.AddrPC.Offset;
        alignas(SYMBOL_INFO) std::array<char, sizeof(SYMBOL_INFO) + 512> room{};
        auto* symbol = reinterpret_cast<SYMBOL_INFO*>(room.data());
        symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
        symbol->MaxNameLen = 511;
        DWORD64 past = 0;
        const bool named = SymFromAddr(process, at, &past, symbol) != FALSE;
        IMAGEHLP_LINE64 line{};
        line.SizeOfStruct = sizeof(line);
        DWORD column = 0;
        const bool placed = SymGetLineFromAddr64(process, at, &column, &line) != FALSE;
        PRED_LOG_CRITICAL(Engine, "  {:x} {} {}:{}", at - SymGetModuleBase64(process, at), named ? symbol->Name : "?", placed ? line.FileName : "", placed ? line.LineNumber : 0);
    }
    Log::Flush();
    return EXCEPTION_EXECUTE_HANDLER;
}
} // namespace

void InstallCrashLog()
{
    SetUnhandledExceptionFilter(WriteDown);
}
#else
void InstallCrashLog() {}
#endif
} // namespace pred
