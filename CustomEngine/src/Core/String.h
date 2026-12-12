// String.h : UTF-8 <-> UTF-16 変換ヘルパ
#pragma once

#include <windows.h>
#include <string>

namespace Str {

    inline std::wstring Utf8ToWide(const std::string& s) {
        if (s.empty()) return std::wstring();
        const int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
        std::wstring out(static_cast<size_t>(len), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], len);
        return out;
    }

    inline std::string WideToUtf8(const std::wstring& w) {
        if (w.empty()) return std::string();
        const int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
        std::string out(static_cast<size_t>(len), '\0');
        WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &out[0], len, nullptr, nullptr);
        return out;
    }

} // namespace Str
