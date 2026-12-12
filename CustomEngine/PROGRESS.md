# PROGRESS.md - 実装状況・進捗・次のタスク

更新日時: 2026-12-07

## 依存関係(解決済み)
- **vcpkg**: `C:\school\tools\vcpkg` (2026-11-30)
- **Assimp 6.0.0.6** (vcpkg `assimp:x64-windows`, VC145ビルド)
  - インポート lib: `installed/x64-windows/lib/assimp-vc145-mt.lib`
  - 実行時DLL(要binコピー, `@build.cmd`が自動): `assimp-vc145-mt.dll` + 依存
    `libz.dll / kubazip.dll / libminizip.dll / poly2tri.dll / pugixml.dll`

## 実装済み・検証済み

### Phase 1: 描画基盤 ✅
- D3D11(実GPU driver=1 + デバッグレイヤ) / スワップチェーン / 深度ステンシル
- HLSL 実行時コンパイル / VB・IB・入力レイアウト・定数バッファ / カメラ / レンダラ
- `--smoke-test` → **終了コード0**

### Phase 2: モデル読み込み(コア) ✅ 検証済み
- `IModelLoader` インターフェース(Assimp非公開) + `AssimpModelLoader`
- `Model` / `ModelData::SubMesh` / `ModelData::Material` / `ModelData::LitVertex`
- Assimp → position/normal/texcoord/index + 複数submesh + 複数material + 境界球
- `shaders/Model.hlsl`: ベース色 + albedo + 簡易ディレクショナルライト
- `Renderer::RenderModel`(materialごとにbaseColor/opacity→albedo SRVバインド→描画)
- **検証**: `probe.obj` → `3 submesh / 4 material / 36 vertex` → 描画 → 終了コード0

### Phase 2: テクスチャ読込(WIC) ✅ 検証済み
- `Texture`(WIC `IWICBitmapSource::CopyPixels` → `B8G8R8A8_UNORM` → SRV)
- `TextureManager`(パス正規化キャッシュ=二重読込防止 / 既定の白テクスチャ)
- COM初期化(`CoInitializeEx`)をEngineで管理, `windowscodecs.lib` 追加
- Assimp`AI_MATKEY_TEXTURE_DIFFUSE(0)`→相対パス解決→`TextureManager`→`Material::albedo`
- **検証**: `probe.bmp`(WIC生成)→WICデコード`32x32`→albedoバインド→描画→終了コード0

### Phase 3: ブレンドモード + 半透明ソート ✅ 検証済み
- ブレンドステート4種(Opaque / AlphaBlend / Additive / Multiply)を生成し登録
  - Multiply は D3D11 に `BLEND_OP_MODULATE` が無いため `SrcBlend=DEST_COLOR, DestBlend=ZERO, BlendOp=ADD` で実現
- 深度ステート2種(不透明=書き込み有 / 半透明=書き込み無)
- `Renderer::RenderModel` を不透明パス(深度書込ON)→半透明パス(深度書込OFF, カメラ距離で**遠景優先ソート**)の2パス分割
  - `ModelData::SubMesh::center` をローダで重心計算し、ソート代表点として使用
  - 半透明判定は `blend != Opaque || opacity < 1`。`AI_MATKEY_OPACITY`(`d`)で opacity を検出
- `probe.mtl` に `d 0.35 / d 0.55` を追加してM1/M2を半透明化
- **検証**: `blend split: 2 opaque / 2 transparent material` → 2パス実行 → 終了コード0

### Phase 2: リソース管理(キャッシュ) ✅ 検証済み
- `Resources/ResourceManager.h/.cpp`(モデル/テクスチャのキャッシュを一元管理)
  - `models_` を正規化パスキーの `map<string, unique_ptr<Model>>` でキャッシュ(二重読み込み防止)
  - `TextureManager` を内部所有。`Engine` は直接所有をやめ `ResourceManager` 経由に一本化
  - `Initialize / LoadModel / DefaultTexture / Shutdown`(Shutdown は device_ 停止前)
- **検証**: `--smoke-test` で同一パス再要求→同一ポインタ返却(`Model cache verified`)→終了コード0

### Phase 3: ノード階層TRS + 複数インスタンス描画 ✅ 検証済み
- **ローダ**: `aiNode` 階層を再帰し `local * parentWorld` で変換を累積、頂点位置へベイク。
  法線は `InverseTranspose3x3(world)` で変換(逆転置)。行ベクトル(`v * M`)準拠
- **Math**: `Scale/RotationX/RotationZ`, `InverseTranspose3x3`, `TransformPoint/TransformVector` 追加
- **描画**: `Model.hlsl` に `Model` 行列(b0)を追加し頂点へ適用。`RenderModel` が
  `worldMatrices[] × submeshes` を描画(半透明はインスタンス×submesh をワールド中心で遠景優先ソート)
- **修正**: `Shader::Apply` が `b0` を VS のみバインドしていた不備を PS へもバインド
- **検証**: TRS自己検証 `pos(7,0,0)=OK / nrm(0.2)=OK`(非同一変換の実挙動担保)。
  probe は同一(3 submesh/36 vertex)で退行なし。2インスタンス描画→終了コード0

### Phase 7(部分): 実形式(glTF)での階層TRS検証 ✅ 検証済み
- `Engine::VerifyHierarchyWithGltf()`: `probe_nodes.gltf + .bin` を自動生成して読込検証
  - Root `translate(0,0,-2)` + 子 `TriNode` `translate(10,1,0)`、ローカル三角形の AABB 中心を検証
- **致命的バグ修正**: `aiMatrix4x4` は平行移動を**第4列(a4,b4,c4)**に保持(列ベクトル方式)。
  行ベクトル方式(第4行)へは**転置**が必要。誤変換だと全実アセットの位置が壊れていた
- **検証**: `Hierarchy glTF center=(10.500,1.500,-2.000) expect(10.500,1.500,-2.000) OK`
  2階層の合成が実データ(glTF)で正しくベイク。probe 退行なし・終了コード0

### シーン階層(Scene) ✅ 検証済み
- `Graphics/Scene.h/.cpp`: `SceneNode{local,parent,model}`。`AddNode/SetModel/WorldMatrix/Render`
  - `WorldMatrix` は親チェーンを遡り `local * parentWorld`(行ベクトル)で合成(深度上限ガード)
  - `model` を持たないノードはグループ(中間変換)、描画は各ノードのワールドで `RenderModel` を呼ぶ
- `Engine`: バックバッファクリアを1回に集約(`RenderModel` 側のクリアを撤去しCaller責務へ)、
  シーンを「ルート + 2インスタンス」で構築。`VerifySceneHierarchy()` 追加
- **検証**: `Scene hierarchy: childWorldPos(7.000,0.000,0.000) ... OK`(親 translate(5)+子 translate(2)=7)
  `Scene built: 3 nodes` → 描画 → 終了コード0

### グローバル半透明ソート(シーン) ✅ 検証済み
- `Renderer::RenderGroups(camera, shader, defaultAlbedo, lightDir, groups, count)` を追加し、
  旧 `RenderModel` を置換。**全ノード×インスタンス×サブメッシュの透明項目を1リストに集約**し
  ワールド中心のカメラ距離で**グローバル遠景優先ソート**→深度書込 OFF で描画(不透明パスは全モデル)
- `Scene::Render` は各ノードのワールド行列を先に計算し `DrawGroup` 配列にして 1 回呼び出す
- **検証**: `TransparentSort global: 4 items order=OK firstDist2=16.660 lastDist2=9.360`
  2ノード×2透明サブメッシュ=4項目が全体ソート、距離が非増加(遠景優先)で正しい → 終了コード0
- (旧: モデル単位ソート) 制約は解消済み

### テクスチャUV経路 ✅ 検証済み
- `probe.obj` を **UV付き立方体**(`vt` 4点+各面頂点へ巡回適用)へ再生成。従来 `//`(UV無し)で
  albedo を (0,0) しか読んでいた実アセットでのギャップを解消
- `ModelData::SubMesh` に `uvMin/uvMax`、ローダが頂点読込時にUV範囲を集計して保持
- `Engine::VerifyTextureUV()` が UV 範囲を検証
- **検証**: `Texture UV span: u[0.000..1.000] v[0.000..1.000] OK`
  (OBJ`vt`→Assimp`mTextureCoords[0]`→`LitVertex.texCoord`→GPU が正しく [0,1] を張る) → 終了コード0

## 未着手 / 残タスク

- (P3残) Additive/Multiply の**実アセットでの目視検証**(状態生成済, 現時点は AlphaBlend 経由で半透明描画のみ実挙動確認)
- (P3残) 法線マップ / 発光(セルフライティング) / マルチテクスチャ
- (P3残) 非一様スケール時のワールド法線は頂点ベイク済みだが、動的な非一様スケールは
  行列に併せて法線行列(CPU or HLSL)で正しく変換(Phase 7 で実アセット確認)
- (P4) **動的アニメーション** — `Scene::SetLocal` で毎フレーム更新する枠組みは用意。ボーン/ノード
  アニメは `Model` に `AnimationClip` + 実行時 `SceneNode` の local 更新を接続
- (P7) **Unity実FBX/実glTFアセット**を投入し、左手系(`MakeLeftHanded` の要否)・**UV上下反転の
  向き(`aiProcess_FlipUVs`)の実地確認**・スケルトン・マテリアル検証(回転/平行移動の転置バグは解消済)
- Phase 4: スケルトン・ボーンウェイト・スキニング・アニメーション再生
- Phase 5: Particle System
- Phase 6: 各種ライト・シャドウマッピング
- Phase 7: Unity FBX Exporter 実アセット検証
- Phase 8: 品質改善・ドキュメント

## 次のタスク(推奨順)

1. **実 FBX/glTF を `data/` に投入**し、左手系Z反転・UV・マテリアルを実データで確定(Phase 7)。
2. **GPU インスタンシング**(単一 DrawIndexed で多数インスタンス)で描画性能を底上げ。
3. 実行時の動的アニメーション(Phase 4 スケルトン/スキニング)へ着手。
