#pragma once
//-----------------------------------------------------------------------------
//! @file   Tonemap.h
//! @brief  Stage4 E3: native tonemapping blit seam for the SystemDraw
//!         HDR->backbuffer pass (old path = CopyToRenderTarget via DxLib
//!         DrawPrimitive2DToShader). ASCII-only comments.
//!
//! Default = old DxLib blit (zero behaviour change). The command line flag
//! "--native-tonemap" switches to a native fullscreen-triangle blit: minimal
//! pass-through pixel shader sampling t0 (linear + clamp, matching DxLib
//! BILINEAR + CLAMP), sampling the HDR texture's own SRV, no depth. The
//! engine ps_tonemapping.fx currently passes color through unchanged (ACES
//! and gamma are commented out in the .fx), so pixel-identical output is the
//! acceptance criterion.
//!
//! State sequence mirrors the old path exactly: save GetRenderTarget(),
//! bind dest RTV (no DSV) + viewport/scissor, draw, then restore the saved
//! target desc. RenderVertex() runs before native drawing per plan section 8.
//! Returns false (old path then executes) when the flag is off or init fails.
//-----------------------------------------------------------------------------
#include "System/Graphics/Texture.h"

class Tonemap {
public:
    //! @brief Native blit attempt. Returns true when drawn natively, false
    //!        when the flag is off or init failed (caller must use the old
    //!        CopyToRenderTarget path).
    static bool Blit(Texture* dest_render_target, Texture* source_texture);
};
