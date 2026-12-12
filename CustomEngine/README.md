# CustomEngine

C++ / DirectX 11 ベースの独自3D描画エンジン。
既存のDXライブラリ(DXLib)依存から脱却し、Unity Asset Storeの3Dアセットを
FBX経由で取り込んで描画できる環境を目標とする。

> 注意: このフォルダは既存の `BaseProject2026_0711_end` (DXLibプロジェクト) とは
> **完全に独立**しています。両者を混ぜません。

## 技術構成

- C++17 / DirectX 11 / HLSL (実行時コンパイル)
- ビルド: premake5 + MSBuild (Visual Studio 2026)
- 将来: Assimp (モデル) / WIC (テクスチャ)

## ビルド手順

```
:: Debug ビルド
.\@build.cmd Debug

:: Release ビルド
.\@build.cmd Release
```

生成物:
- `CustomEngine.slnx` / `CustomEngine.vcxproj` (premake5 が生成, Git管理外)
- `bin\CustomEngine.exe`

> `@build.cmd` は同梱の `premake5.exe` を既存プロジェクトの `bin` から借用します。

## 実行

```
bin\CustomEngine.exe            # ウィンドウを開いて描画ループ
bin\CustomEngine.exe --smoke-test  # 1フレーム描画までを検証して即終了 (CI/動作確認用)
```

## ディレクトリ構成

```
CustomEngine/
  premake5.lua        # ビルド定義
  @build.cmd          # 生成+ビルド
  src/
    Core/     Types, Config, Math, Log
    Graphics/ GraphicsDevice, Shader, Mesh, Camera, Renderer
    Engine/   Engine (ウィンドウ・ループ統合)
    WinMain.cpp
  shaders/    HLSL (Basic.hlsl など)
  data/       Materials / Models / Textures (読み込み用)
  tools/      補助ツール
  README.md / DEVELOPMENT.md / PROGRESS.md / CHANGELOG.md
```

## 現在の状態

- **Phase 1 (描画基盤): 完了・実機検証済み**
- Phase 2以降は未着手 (モデル読み込みには Assimp が必要)

詳細は `PROGRESS.md` を参照してください。
