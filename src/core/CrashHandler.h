#pragma once
#include <Windows.h>
#include <DbgHelp.h>
#include <fstream>
#include <filesystem>
#include <ctime>
#include <cstdio>
#include "core/Logger.h"

#pragma comment(lib, "DbgHelp.lib")

class CrashHandler {
public:
    static void Install() {
        SetUnhandledExceptionFilter(OnCrash);
        FROS_LOG_INFO("Crash handler installed.");
    }

private:
    static LONG WINAPI OnCrash(EXCEPTION_POINTERS* ep) {
        static bool inHandler = false;
        if (inHandler) return EXCEPTION_EXECUTE_HANDLER;
        inHandler = true;

        try {
            char exePath[MAX_PATH];
            GetModuleFileNameA(NULL, exePath, MAX_PATH);
            auto dir = std::filesystem::path(exePath).parent_path();

            std::time_t t = std::time(nullptr);
            std::tm tm{};
            localtime_s(&tm, &t);
            char fname[128];
            snprintf(fname, sizeof(fname), "crash [%04d.%d.%d_%02d%02d%02d].txt",
                tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                tm.tm_hour, tm.tm_min, tm.tm_sec);
            auto path = dir / fname;

            std::ofstream out(path);
            if (out.is_open()) {
                out << "=== FroS Engine Crash Report ===\n";
                out << "Exception code: 0x" << std::hex << ep->ExceptionRecord->ExceptionCode << "\n";
                out << "Exception addr: 0x" << ep->ExceptionRecord->ExceptionAddress << "\n\n";

                out << "=== Recent Logs ===\n";

                const auto recentLogs = FrosLogger::Get().GetEntriesSnapshot();

                for (const LogEntry& e : recentLogs) {
                    const char* tag = "INFO";

                    switch (e.level) {
                    case LogLevel::Critical: tag = "CRIT"; break;
                    case LogLevel::Info:     tag = "INFO"; break;
                    case LogLevel::Verbose:  tag = "VERB"; break;
                    case LogLevel::Warn:     tag = "WARN"; break;
                    case LogLevel::Error:    tag = "ERR "; break;
                    case LogLevel::Command:  tag = "CMD "; break;
                    }

                    out << e.time << " [" << tag << "] "
                        << e.message << "\n";
                }

                out << "\n=== Stack Trace ===\n";
                HANDLE process = GetCurrentProcess();
                HANDLE thread = GetCurrentThread();
                SymInitialize(process, NULL, TRUE);

                CONTEXT ctx = *ep->ContextRecord;
                STACKFRAME64 frame{};
                frame.AddrPC.Offset = ctx.Rip; frame.AddrPC.Mode = AddrModeFlat;
                frame.AddrFrame.Offset = ctx.Rbp; frame.AddrFrame.Mode = AddrModeFlat;
                frame.AddrStack.Offset = ctx.Rsp; frame.AddrStack.Mode = AddrModeFlat;

                char symBuf[sizeof(SYMBOL_INFO) + 256];
                SYMBOL_INFO* sym = (SYMBOL_INFO*)symBuf;
                sym->SizeOfStruct = sizeof(SYMBOL_INFO);
                sym->MaxNameLen = 255;

                IMAGEHLP_LINE64 lineInfo{};
                lineInfo.SizeOfStruct = sizeof(lineInfo);

                for (int i = 0; i < 32; ++i) {
                    if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, thread, &frame,
                        &ctx, nullptr, SymFunctionTableAccess64,
                        SymGetModuleBase64, nullptr))
                        break;
                    if (frame.AddrPC.Offset == 0) break;

                    DWORD64 disp = 0;
                    if (SymFromAddr(process, frame.AddrPC.Offset, &disp, sym))
                        out << "  [" << i << "] " << sym->Name;
                    else
                        out << "  [" << i << "] <unknown>";

                    DWORD lineDisp = 0;
                    if (SymGetLineFromAddr64(process, frame.AddrPC.Offset, &lineDisp, &lineInfo))
                        out << " (" << lineInfo.FileName << ":" << lineInfo.LineNumber << ")";
                    out << "\n";
                }
                SymCleanup(process);
                out.close();
            }
        }
        catch (...) {}

        MessageBoxA(NULL,
            "FroS Engine has crashed.\nCrash report saved next to the .exe.\nPlease send it to developers.",
            "FroS Engine Crash", MB_OK | MB_ICONERROR);
        return EXCEPTION_EXECUTE_HANDLER;
    }
};