# DEVELOPMENT.md - 設計方針・開発ルール

## 目的
DXLib/MV1非依存の独自3Dエンジン。UnityアセットをFBX経由で読み込み、
モデル・テクスチャ・マテリアル・半透明・アニメーション・エフェクトを扱えること。

## アーキテクチャ原則

- **描画とゲームロジックの分離**: `GraphicsDevice`/`Renderer` は描画のみ責務。
- **Assimp等の外部依存の閉じ込め**: モデル読み込みはローダー内部に閉じ込め、
  差し替え可能にする (Phase 2で `IModelLoader` を導入予定)。
- **責務ごとにクラス分離**: Engine / Renderer / GraphicsDevice / Model / Mesh /
  Material / Texture / Shader / Camera / AnimationController / Skeleton /
  ParticleSystem / RenderQueue / ResourceManager。
- **RAII**: DirectXオブジェクトは `Microsoft::WRL::ComPtr` で管理、生ポインタの
  所有権を持たせない。リソースはスコープ末で確実に解放。
- **マジックナンバー禁止**: 既定値は `src/Core/Config.h` に集約。

## 座標系・数学の規約 (重要)

- **左手系**: +X 右, +Y 上, +Z 奥。
- **行ベクトル・行優先行列**: 変換は `v * M`。順序は `world * view * proj`。
- 変換はGPU側で `mul(float4(pos,1), ViewProj)` の形 (DirectXTKと同規約)。
- 行列はCPU側で `Math::Float4x4` を構築し、定数バッファへそのままアップロード。
- **FBX読み込み時の座標系/単位/軸/UV/法線変換はローダ側で吸収する** (Phase 2)。
  - DirectXは左手・Y上。Unity(FBX)は左手・Y上だがインポート設定でYが異なる場合あり。
  - UVの原点(Top-Left vs Bottom-Left)と法線の向きを要検証。

## HLSL

- シェーダは実行時に `D3DCompile` でコンパイル (シェーダモデル 5.0)。
- シェーダファイルはビルド対象に含めない (premakeの `files` から除外)。
- cbuffer は register(b0) 規約。マテリアル/ライト/影は後続Phaseでb1以降に拡張。

## 命名・規約 (新規エンジン)

- 基本型は `s32/u32/f32` エイリアス (Core/Types.h)。
- メンバ変数は末尾 `_`。`inline` 変数で複数翻訳単位の定義衝突を回避。
- `#pragma once`。コメントは日本語可 (既存文化に合わせる)。
- 1変更に1目的。既存の書き方に従う。

## ビルドと検証フロー (各ステップの完了条件)

1. `.\@build.cmd Debug` → `Build successful.`
2. `bin\CustomEngine.exe --smoke-test` → **終了コード 0**
   (デバイス作成〜HLSLコンパイル〜1フレーム描画〜Presentまでを検証)
3. 警告を増やさない。

## 依存ライブラリの記録

| ライブラリ | 用途 | 状態 |
|---|---|---|
| DirectX 11 (Windows SDK 10.0.28000) | 描画 | 導入済み |
| d3dcompiler | HLSL実行時コンパイル | 導入済み |
| Assimp | FBX/OBJ/glTF読込 | **未導入 (Phase 2)** |
| WIC | テクスチャ読込 (予定) | 未導入 |
