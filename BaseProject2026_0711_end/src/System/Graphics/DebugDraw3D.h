#pragma once
//-----------------------------------------------------------------------------
//! @file   DebugDraw3D.h
//! @brief  Stage4 E2: native 3D debug draw seam for the DxLib 3D debug
//!         helpers (DrawLine3D/DrawSphere3D/DrawCapsule3D) used by the grid,
//!         collision, frustum and physics overlays. ASCII-only comments.
//!
//! Default = old path: every call goes straight to DxLib (zero behaviour
//! change vs pre-E2). The command line flag "--native-dbgdraw" switches the
//! game call sites to the native pass: lines are collected per frame into a
//! dynamic line-list vertex buffer and drawn by Flush() from WinMain right
//! after SystemDraw() (backbuffer bound), before ImGuiDraw(). That keeps the
//! layer order identical to the old DxLib queue-at-flip behaviour.
//!
//! STATUS (2026-12-09 night10): native path VERIFIED on Title only. In the
//! InGame scene it currently renders BLACK standalone (regression candidate,
//! not caused by E4; see E3_PRESENT_INVESTIGATION.md section 10). Old path
//! (default) remains fully functional everywhere.
//!
//! Camera: the current ComponentCamera pushes view/proj through
//! SetViewProj() = the exact same matrices it writes to b10 CameraInfo, so
//! debug geometry always agrees with the native scene projection. Baked
//! convention matches GameRender: cbuffer stores Transpose(VP), HLSL uses
//! mul(v, M) (row-vector).
//!
//! Native path draws wireframe only: DxLib inside-color fills are not
//! reproduced (documented difference; debug overlay only).
//!
//! Flush() fail-safes to the old path if the native layer cannot init.
//-----------------------------------------------------------------------------

namespace DebugDraw3D {

//! @brief One world-space line segment.
//! @param a,b     endpoints (DxLib world coordinates)
//! @param color   DxLib color (GetColor() result)
//! @param depthTest true = depth-tested (no depth write), false = always
//!        visible. Only meaningful on the native pass; the old path controls
//!        z through the existing SetUseZBuffer3D calls at the call sites.
void Line(const DxLib::VECTOR& a, const DxLib::VECTOR& b, u32 color, bool depthTest = true);

//! @brief Wire sphere approximating DxLib::DrawSphere3D.
//! @param center   world center
//! @param radius   radius
//! @param subdivision  segment count hint (native: rings resolution)
//! @param edgeColor    wire color
//! @param insideColor  DxLib fill color (native path ignores it: wire only)
//! @param wire     DxLib wireframe flag (native path always wires)
//! @param depthTest see Line()
void WireSphere(const DxLib::VECTOR& center, float radius, int subdivision, u32 edgeColor, u32 insideColor, bool wire, bool depthTest = true);

//! @brief Wire capsule approximating DxLib::DrawCapsule3D (see WireSphere).
void WireCapsule(const DxLib::VECTOR& start, const DxLib::VECTOR& end, float radius, int subdivision, u32 edgeColor, u32 insideColor, bool wire, bool depthTest = true);

//! @brief Push current view/proj (row-vector matrices, b10 source).
void SetViewProj(const matrix& view, const matrix& proj);

//! @brief Draw everything collected this frame and clear the buffers.
//!        WinMain: after SystemDraw(), before ImGuiDraw(). No-op on the old
//!        path or when nothing was collected.
void Flush();

}    // namespace DebugDraw3D
