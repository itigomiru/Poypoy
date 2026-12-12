// Log.h : 簡易ロガー (ファイル + 標準出力 + OutputDebugString)
#pragma once

namespace Log {

    void Initialize(const wchar_t* path);
    void Shutdown();

    void Info(const char* fmt, ...);
    void Warn(const char* fmt, ...);
    void Error(const char* fmt, ...);

} // namespace Log
