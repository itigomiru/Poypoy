#pragma once
// ASCII-only.
// Stage4 E1: UI drawing backend switch (PoyPoy_UI / Title / GameOver).
// Default = IMGUI. Command line "--ui-backend=dxlib" restores the old DxLib 2D UI
// for A/B comparison. Only LateDraw() query sites depend on this; no game logic
// (input/scene change/score) uses it.
#include <Windows.h>

enum class UIBackend {
    DXLIB,    // !< Old DxLib 2D drawing (DrawString etc.)
    IMGUI,    // !< ImGui background draw list (default since E1)
};

//! @brief Get the current UI backend
//! @return backend (parsed once from the command line)
inline UIBackend GetUIBackend()
{
    static const UIBackend backend = [] {
        const wchar_t* command_line = GetCommandLineW();
        if(command_line != nullptr && wcsstr(command_line, L"--ui-backend=dxlib") != nullptr)
            return UIBackend::DXLIB;
        return UIBackend::IMGUI;
    }();
    return backend;
}
