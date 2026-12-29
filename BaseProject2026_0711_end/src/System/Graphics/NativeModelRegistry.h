//---------------------------------------------------------------------------
//! @file   NativeModelRegistry.h
//! @brief  Stage4 E4: native(static model) draw registry for the DxLib path.
//!         ASCII only. DEFAULT since Stage4 promotion (opt out with
//!         `--no-native-models` = old DxLib path).
//!         During Scene::Draw, ComponentModel pushes draws; SystemDraw renders
//!         them as ONE pass on the HDR target inside the E0 sandwich
//!         (RenderVertex -> own state -> draw -> RefreshDxLibDirect3DSetting).
//!         Collision/game logic untouched. Animated/skinned models and assets
//!         without an .fbx sibling stay on the DxLib path.
//!         Shading stage per RENDER_MIGRATION_PLAN E4: simple Lambert/rim
//!         (GameRender) first; texture/PBR are later stages.
//---------------------------------------------------------------------------
#pragma once

#include <string>
#include <vector>
#include <unordered_map>

#include <System/VectorMath.h>

class Texture;

namespace NativeModelRegistry {

//! @brief native path enabled? (--native-models present)
bool Enabled();

//! @brief register the .fbx sibling of a loaded .mv1 model for native draw.
//! @param mv1_path   engine model path (e.g. "data/.../moon.mv1")
//! @param mv1_handle initialized DxLib MV1 handle (used for size/position fit)
//! @return native mesh handle (0 = keep DxLib path)
unsigned TryRegister(const std::string& mv1_path, int mv1_handle);

//! @brief E4 Phase1: FBX-first registration for a model that has NO .mv1 asset
//!        (static meshes only). Registers the .fbx sibling of model_path with
//!        fit = identity; the object's own scale (already baked into its world
//!        matrix by ComponentModel) carries the size. No MV1 handle/AABB is
//!        consulted. Flag `--native-models` gated (0 = nothing, keep fallback).
//! @param model_path engine model path (the .mv1 path that was requested)
//! @return native mesh handle (0 = no usable .fbx sibling / flag off)
unsigned TryRegisterFbxOnly(const std::string& model_path);

//! @brief queue one native draw for the current frame
//! @param mesh_handle handle returned by TryRegister
//! @param world       component world matrix (engine row-vector matrix)
//! @param outline     optional RGB outline color (display values 0..1), nullptr = none
//! @param clip_above  optional world height above which nothing is drawn, nullptr = none
void Add(unsigned mesh_handle, const matrix& world, const float* outline = nullptr, const float* clip_above = nullptr);

//! @brief true when static or skinned entries are queued for this frame.
bool HasPending();

//! @brief render all queued native draws on the HDR target (one pass).
//!        Clears the queue. No-op when flag off / queue empty / rt null.
void DrawPass(Texture* hdr_rt);

}    // namespace NativeModelRegistry
