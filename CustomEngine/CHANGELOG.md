# CHANGELOG.md

## [2026-12-07] テクスチャUV経路の検証 (ver 0.6.2)

変更:
- `probe.obj` を UV付き立方体へ(`vt` 4点を用意し各面頂点へ巡回適用, `f v/vt/vn`)
  - 従来は `//`(UV無し)で albedo を (0,0) のみサンプルしていた実テクスチャ経路の未検証点を解消
- `ModelData::SubMesh` に `uvMin/uvMax` を追加。ローダが頂点読込時にUV範囲を集計して保持
- `Engine::VerifyTextureUV()` を追加し、ロード結果のUV範囲を検証

検証: Debugビルド成功 / `--smoke-test` 終了コード0 /
`Texture UV span: u[0.000..1.000] v[0.000..1.000] OK`
(OBJ`vt`→Assimp`mTextureCoords[0]`→`LitVertex.texCoord`→GPU が正しく [0,1] を張る)
既存の全検証(キャッシュ/シーン階層/TRS/glTF/グローバル透明ソート)も維持

残: 実アセットでのUV上下反転の向き(`aiProcess_FlipUVs`)の最終確認は実FBX投入時(Phase 7)

## [2026-12-07] グローバル半透明ソート(シーン) 検証済み (ver 0.6.1)

新規/変更:
- `Renderer::RenderGroups(...)` を追加し、`RenderModel` を置換
  - **全グループ(ノード)×インスタンス×サブメッシュの透明項目を 1 リストに集約**し、
    ワールド中心のカメラ距離で**グローバル遠景優先ソート**してから深度書込 OFF で描画
    (不透明パスはモデル単位ではなく全モデル横断)
  - 透明項目は `SubMesh*/Material*/world*` を保持し、ソート後に各マテリアルの BlendState を適用
- `Scene::Render` は各ノードのワールド行列を先に計算し `Renderer::DrawGroup` 配列にして 1 回呼ぶ
  (旧: ノードごとに `RenderModel` を呼ぶ=透明ソートがモデル単位だった制約を解消)

検証: Debugビルド成功 / `--smoke-test` 終了コード0 /
`TransparentSort global: 4 items order=OK firstDist2=16.660 lastDist2=9.360`
(2ノード×2透明サブメッシュ=4項目が全体ソート・距離非増加=遠景優先) / 既存の検証すべて維持

## [2026-12-07] シーン階層(Scene) 検証済み (ver 0.6.0)

新規:
- `Graphics/Scene.h/.cpp`: `SceneNode{local, parent, model}` とシーン合成レイヤ
  - `AddNode / SetModel / SetLocal / WorldMatrix / Render`
  - `WorldMatrix` は親チェーンを遡り `local * parentWorld`(行ベクトル)で合成(深度上限ガード付き)
  - `model == nullptr` のノードはグループ(中間変換のみ)として扱う

変更:
- `Renderer::RenderModel` はバックバッファのクリアを行わない(Caller の責務へ移動)。
  シーンがノードごとに呼ぶため多重クリアを防止
- `Engine`: 1 フレームのクリアを `Engine::Render` に集約。シーンへ「ルート + 2 インスタンス」を
  構築し描画経路をシーン経由へ移行。`VerifySceneHierarchy()` を追加

検証: Debugビルド成功 / `--smoke-test` 終了コード0 /
`Scene built: 3 nodes (root + 2 model instances)` /
`Scene hierarchy: childWorldPos(7.000,0.000,0.000) expect(7.000,0.000,0.000) OK` /
probe 退行なし

既知の制約: 透明ソートはモデル単位(`RenderModel` 内)。ノード間のグローバル透明ソートは未実装(残)

## [2026-12-07] Phase 7(部分) - glTF階層TRS実データ検証 + 変換バグ修正 検証済み (ver 0.5.1)

新規:
- `Engine::VerifyHierarchyWithGltf()`: `data/Models/probe_nodes.gltf + .bin` を自動生成し読込検証
  - Root `translate(0,0,-2)` + 子 `TriNode` `translate(10,1,0)`、ローカル三角形 AABB 中心が
    ベイク後の期待値 `(10.5,1.5,-2)` と一致するかを確認(実形式 glTF での階層合成テスト)

修正(重要):
- `AssimpModelLoader::ToFloat4x4` が `aiMatrix4x4` を直コピーしていたが、
  `aiMatrix4x4` は平行移動を**第4列(a4,b4,c4)**に保持する列ベクトル方式。本エンジン(行ベクトル,
  第4行)へは**転置**が必要。誤変換ではノードの平行移動が一切適用されていなかった(位置が壊れる)
  → 検証用 glTF で検出、転置変換に修正

検証: Debugビルド成功 / `--smoke-test` 終了コード0 /
`Hierarchy glTF center=(10.500,1.500,-2.000) expect(10.500,1.500,-2.000) OK` /
probe 退行なし(3 submesh 36 vertex)。左手系Z反転の最終確定は実UnityFBXで(残)

## [2026-12-07] Phase 3 - ノード階層TRS + 複数インスタンス描画 検証済み (ver 0.5.0)

新規/変更:
- `Math.h`: `Scale/RotationX/RotationZ`、`InverseTranspose3x3`(法線変換用)、
  `TransformPoint/TransformVector`(行ベクトル `v * M`)を追加
- `AssimpModelLoader`: `ProcessNode` に累積行列を渡し `aiNode` 階層を再帰。
  頂点位置は `TransformPoint(world)`, 法線は `InverseTranspose3x3(world)` で変換(ベイク)。
  境界球/重心も変換後座標で算出。TRS 自己検証ログを追加
- `Model.hlsl`: `Model` 行列(b0)を追加。頂点位置を `Model`→`ViewProj`、法線を `(float3x3)Model` で変換
- `Renderer::RenderModel`: `worldMatrices/instanceCount` を受け、インスタンス×submesh を描画。
  半透明は各サブメッシュのワールド中心で遠景優先ソート。引数なしは単位行列 1 体で後方互換
- `Engine`: スモークで 2 インスタンス(単位 + 回転・縮小・移動)を配置

修正(この版で判明):
- `Shader::Apply` が定数バッファ `b0` を VS にしかバインドせず、PS が `lightDir/baseColor`
  を未バインドで読む不備を解消(`PSSetConstantBuffers(0,...)` を追加)

検証: Debugビルド成功 / `--smoke-test` 終了コード0 /
`TRS self-check: pos(7.000,0.000,0.000)=OK nrm(0.200)=OK` / probe 同一(3 submesh 36 vertex)退行なし /
2インスタンス描画成功

## [2026-12-07] Phase 2 - ResourceManager(モデル/テクスチャキャッシュ) 検証済み (ver 0.4.0)

新規:
- `Resources/ResourceManager.h/.cpp`
  - モデルを正規化パスキーの `std::map<string, unique_ptr<Model>>` でキャッシュ(二重読み込み防止)
  - `TextureManager` を内部所有。`Initialize/LoadModel/DefaultTexture/Shutdown`
  - `Shutdown()` は device_ 停止前(`Engine::Shutdown`)に呼び GPU リソース解放順序を保つ

変更:
- `Engine`: `TextureManager textureManager_` / `Model model_` / `hasModel_` を
  `ResourceManager resources_` + `Model* loadedModel_` に置換。描画は `*loadedModel_` と
  `resources_.DefaultTexture()` 経由。`AssimpModelLoader` 直接 include を撤去
- スモークで同一パスを 2 度要求し同一ポインタ返却を検証(キャッシュ動作の証跡)

検証: Debugビルド成功 / `--smoke-test` 終了コード0 /
`Model cache verified: second request returned same pointer.` / テクスチャ+半透明描画も維持

## [2026-12-07] Phase 3 - ブレンドモード + 半透明ソート 検証済み (ver 0.3.0)

新規:
- `Renderer` に BlendState 4種(Opaque/AlphaBlend/Additive/Multiply)と
  DepthStencilState 2種(不透明=書込有 / 半透明=書込無)を追加
- `ModelData::SubMesh` に `center`(ソート代表点)、ローダが重心計算して設定
- `Camera::Position()` アクセサ追加

変更:
- `Renderer::RenderModel` を **不透明パス(深度書込ON)→半透明パス(深度書込OFF,
  カメラ距離で遠景優先ソート)** の2パスへ分割。半透明はマテリアル毎に BlendState を切替
- `AssimpModelLoader`: `opacity<1` を AlphaBlend と判定。読み込み時に
  `blend split: N opaque / M transparent` をログ出力
- プローブ `probe.mtl` の M1/M2 に `d 0.35 / d 0.55` を付与(半透明化で実描画経路を検証)

修正(この版のSDK 10.0.28000で判明):
- `D3D11_BLEND_DESC` に `IndependentBlendingEnable` は無い(ゼロ初期化で既定) → 除去
- `D3D11_BLEND_DCOLOR` は `D3D11_BLEND_DEST_COLOR`
- D3D11 に `D3D11_BLEND_OP_MODULATE` は無い → Multiply は
  `SrcBlend=DEST_COLOR, DestBlend=ZERO, BlendOp=ADD` で実現

検証: Debugビルド成功 / `--smoke-test` 終了コード0 /
`blend split: 2 opaque / 2 transparent` → 不透明/半透明の2パス・ソート経路を実行

## [2026-12-07] Phase 2 - テクスチャ読込(WIC) 検証済み (ver 0.2.1)

新規:
- `Core/String.h`(UTF-8/UTF-16変換)
- `Resources/Texture.h/.cpp`(WIC `CopyPixels` → `B8G8R8A8` → SRV)
- `Resources/TextureManager.h/.cpp`(パス正規化キャッシュ / 既定の白テクスチャ)

変更:
- `Model.hlsl`: albedo テクスチャ登録(t0/s0)をサンプルして色に乗算
- `Material` に `const Texture* albedo` を追加(所有せず参照)
- `IModelLoader::Load` に `TextureManager*` を追加, Assimp`DIFFUSE`→相対パス解決→読込
- `Renderer::RenderModel` で submesh ごとに albedo SRV を PSSetShaderResources
- `Engine`: COM初期化/解放, TextureManager初期化, 検証用 `probe.bmp`(WICエンコード)生成

修正(この版のSDK/wincodecで判明):
- ピクセル形式GUIDは `GUID_WICPixelFormat32bppBGRA`
- `IWICBitmapFrameEncode::WritePixels` は4引数(numLines,stride,bufSize,pixels)
- 本SDKの`IWICBitmap`に`Map/Unmap`は無く、読取は`IWICBitmapSource::CopyPixels`へ変更
- `CreateNewFrame`2nd/IWICBitmapFrameEncode::Initialize は`IPropertyBag2`→`nullptr`で既定

検証: Debugビルド成功 / `--smoke-test` 終了コード0 /
probe.bmp生成→WICデコード`32x32`→albedoバインド→描画成功

## [2026-12-07] Phase 2 - モデル読み込み(コア) 検証済み (ver 0.2.0)

新規:
- 依存: vcpkg(`C:\school\tools\vcpkg`) + Assimp 6.0.0.6(x64-windows, VC145)
- `Resources/IModelLoader.h`(抽象IF) / `AssimpModelLoader.h/.cpp`(Assimpを内部に閉じ込める)
- `Graphics/Model.h`(Model / ModelData::SubMesh / Material / BlendMode / LitVertex)
- `shaders/Model.hlsl`(ベース色 + 簡易DL)
- `Renderer::RenderModel`(material単位でbaseColor/opacityをCB設定→submesh描画)
- `Math::Float2` 追加
- プローブOBJ/MTLの自動生成(`data/Models/probe.*`)で検証可能に

変更:
- premake: vcpkgのinclude/lib/links(`assimp-vc145-mt`, `windowscodecs`)追加
- `@build.cmd`: ビルド後に `installed/x64-windows/bin/*.dll` を bin へコピー
- Engine: モデル初期化・`Render()`でのモデル/三角形フォールバック・Shutdown追加

修正:
- Assimp6の `aiMesh` フィールドは `mNumVertices`(`mVertexCount`ではない)
- DLL依存(libz/kubazip/libminizip/poly2tri/pugixml)未コピーで落ちた→全DLLコピー化
- premakeの`postbuildcommands`で`!`が残るためDLLコピーは`@build.cmd`へ移動

検証: Debugビルド成功 / `--smoke-test` 終了コード0 /
probe.obj読込 `3 submesh 4 material 36 vertex` → モデル描画成功

## [2026-12-07] Phase 1 - 描画基盤 完了 (ver 0.1.0)

新規:
- `CustomEngine` プロジェクトを独立作成(premake5 + MSBuild, C++17, x64)
- `GraphicsDevice`: D3D11デバイス/スワップチェーン/RTV/深度ステンシル/ビューポート/クリア/Present
  - ハードウェア→WARP フォールバック、デバッグレイヤ付き作成
- `Shader`: HLSL実行時コンパイル、入力レイアウト、定数バッファ、バインド
- `Mesh`: VB/IB作成と DrawIndexed
- `Camera`: 透視/正射影(左手系・行ベクトル)、ビュー/プロジェクション生成
- `Renderer`: レンダラステート・深度ステート・描画パス(Phase1はCULL_NONE)
- `Engine`: ウィンドウ・メッセージループ・初期化、`--smoke-test` 内蔵
- `Core`: Types / Config(既定値集約) / Math(Float3/Float4/Float4x4) / Log
- `shaders/Basic.hlsl`(頂点色付き三角形)
- README / DEVELOPMENT / PROGRESS / CHANGELOG / .gitignore

修正(ビルド/実機検証で判明した点):
- Windows SDK(10.0.28000)に合わせ API 名を修正:
  `RSSetViewports`(≠Viewport)、`D3D11_SUBRESOURCE_DATA` は
  `SysMemPitch`/`SysMemSlicePitch`、`D3D11_CREATE_DEVICE_DEBUG`(≠_FLAG_DEBUG)
- `const char*` 定数は外部リンケージ → `inline` 化で多重定義解消
- enum `Projection` がメソッド名と衝突 → `ProjectionMode` に改称
- `IASetIndexBuffer` は生ポインタ渡しが正しい(GetAddressOf→Get)
- `@build.cmd`: 日本語コメント(cp932誤パース)を除去しASCII化、`.slnx`対応
- premake: HLSLをビルド対象外に、`cppstandard`→`/std:c++17`、`warnings "Extra"`
- GUIサブシステムの `__argc/__argv` 不安定 → `GetCommandLineW()` で判定
- ログを exe 同梱の絶対パスへ変更

検証: Debugビルド成功 / `--smoke-test` 終了コード0(実GPU+デバッグレイヤ)
