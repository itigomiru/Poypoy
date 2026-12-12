// WinMain.cpp : エントリーポイント
#include <windows.h>
#include <string>

#include "Core/Config.h"
#include "Core/Log.h"
#include "Engine/Engine.h"
#include "Resources/AssimpProbe.h"

namespace {
    std::wstring GetLogPathNextToExe() {
        wchar_t buffer[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, buffer, MAX_PATH);
        std::wstring path(buffer);
        const size_t slash = path.find_last_of(L"\\/");
        if (slash != std::wstring::npos) path = path.substr(0, slash + 1);
        path += L"Log.txt";
        return path;
    }
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/, LPWSTR /*lpCmdLine*/, int nCmdShow) {
    Log::Initialize(GetLogPathNextToExe().c_str());
    Log::Info("=== CustomEngine start (cmdShow=%d) ===", nCmdShow);

    const wchar_t* cmdLine = GetCommandLineW();
    const bool smokeTest = (wcsstr(cmdLine, L"--smoke-test") != nullptr);
    Log::Info("smokeTest=%d", smokeTest ? 1 : 0);
    ProbeAssimp();

    s32 result = 0;
    Engine engine;

    if (smokeTest) {
        result = engine.SmokeTest(hInstance) ? 0 : 1;
    } else {
        if (!engine.Initialize(hInstance, nCmdShow)) {
            result = 1;
        } else {
            result = engine.Run();
        }
    }

    Log::Info("Exit code=%d", result);
    Log::Shutdown();
    return result;
}
