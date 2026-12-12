//---------------------------------------------------------------------------
//! @file   InputBackend.h
//! @brief  E5-A: input backend selection. `--input-backend=native` selects
//!         native Win32/XInput sources; default (absent) keeps DxLib.
//!         The Input facade signatures are unchanged either way.
//!         ASCII only.
//---------------------------------------------------------------------------
#pragma once

namespace Input {

//! @brief native input sources? (parsed once from the command line)
inline bool UseNativeInput()
{
    static const bool s_native = [] {
        const wchar_t* cl = GetCommandLineW();
        return cl != nullptr && wcsstr(cl, L"--input-backend=native") != nullptr;
    }();
    return s_native;
}

}    // namespace Input
