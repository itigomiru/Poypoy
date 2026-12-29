#pragma once
//-----------------------------------------------------------------------------
//! @file   Tonemap.h
//! @brief  HDR -> backbuffer pass of SystemDraw. ASCII-only comments.
//!
//! linear = true : the frame holds linear light (native models were drawn):
//!                 bloom, exposure, ACES, sRGB encode, FXAA.
//! linear = false: the frame holds display-ready DxLib colors: plain copy.
//! Returns false (the caller then uses CopyToRenderTarget) when opted out with
//! --no-native-tonemap or when initialization failed.
//-----------------------------------------------------------------------------
#include "System/Graphics/Texture.h"

class Tonemap {
public:
    //! @brief Native blit attempt. Returns true when drawn natively, false
    //!        when the flag is off or init failed (caller must use the old
    //!        CopyToRenderTarget path).
    static bool Blit(Texture* dest_render_target, Texture* source_texture, bool linear);
};
