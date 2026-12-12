#pragma once
//---------------------------------------------------------------------------
//! @file   DxCoexistLayer.h
//! @brief  Stage4 E0: native DX11 coexistence experiment (RENDER_MIGRATION_PLAN.md
//!         E0). Draws a GameRender crystal + ParticleManager FX inside the legacy
//!         DrawEffekseer3D() hook position (after SystemDraw tonemap, before
//!         ImGuiDraw) while sharing the DxLib-owned device / context / RTV / DSV
//!         with the MV1 scene. No second device, no swapchain change, no existing
//!         draw removed. Inert when --dx11-coexist is not passed at startup.
//!
//! Ordering rules baked in (see plan section 8):
//!   DxLib::RenderVertex()  -> native draws (own state) ->
//!   DxLib::RefreshDxLibDirect3DSetting()
//! State-restore cadence and bound-CB evidence are logged to coexist_status.txt.
//---------------------------------------------------------------------------

class DxCoexistLayer {
public:
    //! Init after DxLib_Init (device is valid then). Returns false on any hard
    //! failure; the layer then stays inert and the game runs untouched.
    static bool Init();

    //! Simulation tick from UpdateEffekseer3D() (CPU only, no GPU state touched).
    static void Update();

    //! Native coexistence draw from DrawEffekseer3D(). Safe to call every frame.
    static void Draw();

    //! GPU resource release. Call after the main loop, before DxLib_End().
    static void Shutdown();
};
