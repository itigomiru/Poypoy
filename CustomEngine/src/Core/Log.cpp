// Log.cpp : 簡易ロガー実装
#include "Core/Log.h"
#include "Core/Types.h"

#include <windows.h>
#include <cstdarg>
#include <cstdio>

namespace {

    FILE*   g_file = nullptr;
    constexpr s32 kMaxLine = 1024;

    void Write(const char* tag, const char* fmt, va_list args) {
        char message[kMaxLine];
        vsnprintf(message, kMaxLine, fmt, args);

        char line[kMaxLine + 32];
        snprintf(line, sizeof(line), "[%s] %s\n", tag, message);

        if (g_file) {
            fputs(line, g_file);
            fflush(g_file);
        }
        OutputDebugStringA(line);
    }

} // namespace

namespace Log {

    void Initialize(const wchar_t* path) {
        if (g_file) return;
        if (path) {
            _wfopen_s(&g_file, path, L"w");
        }
    }

    void Shutdown() {
        if (g_file) {
            fclose(g_file);
            g_file = nullptr;
        }
    }

    void Info(const char* fmt, ...) {
        va_list args; va_start(args, fmt); Write("INFO ", fmt, args); va_end(args);
    }
    void Warn(const char* fmt, ...) {
        va_list args; va_start(args, fmt); Write("WARN ", fmt, args); va_end(args);
    }
    void Error(const char* fmt, ...) {
        va_list args; va_start(args, fmt); Write("ERROR", fmt, args); va_end(args);
    }

} // namespace Log
