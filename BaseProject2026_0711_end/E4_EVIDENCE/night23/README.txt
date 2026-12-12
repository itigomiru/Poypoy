E4 Crystal 清視 A/B 撮影・比較 — night23 (2026-12-11)
目的: E4-GのCrystal PBRと従来Lambertの視覚差を、コライダーgizmo等に邪魔されず比較。撮影・調査のみ(コード/アセット/マテリアル値/シェーダー/フラグ既定/E3/E6/工程番号 変更なし・commit/pushなし)。

== 1. Gizmo非表示 ==
- 緑のワイヤーはJoltではない(USE_JOLT_PHYSICS=off)。`ComponentCollisionCapsule.cpp:189`等のDxLib描画で、`SystemMain.cpp:411`の**F5**(show_debug/gui/grid/fps切替)が既存トグル。
- しかし**F5キー入力(キーボード注入)がエンジンへ届かず**無効(DxLibがDirectInput経由入力の可能性)。SetForegroundWindow/AttachThreadInputでfg確認済でも不可。→キー注入ではgizmo消せない(制約)。
- 代替の**既存設定(data/Game.ini)**: `GUIEditor=False`(→show_debug=false)、`ShowGrid=False`、`ShowFPS=False`でコライダgizmo+グリッド+FPS+青フラストレスラインが全て消える(`NativeModelRegistry`描画は`--native-models`依存で無関係=描画継続)。撮影中はこれを使用、**撮影後に原値(True)へ完全復元**(git diff空を確認済)。
- 参考画像: `Zref_gizmo_ON_overlay.png`(gizmo/グリッド/FPS有=通常/F5失敗時), `Zref_gizmo_OFF_via_ini.png`(iniでgizmo消/PBR)。

== 2. A/B撮影方法と制約 ==
- Releaseビルド。起動は**キー不要の `--scene-cycle=1`**(起動3.5s後に自動でInGame)。キー注入不可のためSPACE不使用。
- A=`--native-models`(Lambert) / B=`--native-models --native-pbr`(PBR)。各4枚を起動からの固定時間オフセット(約+4/+8/+14/+22s InGame)で撮影(時刻マッチング)。
- **制約**: InGameカメラは自動トップダウン(固定pitch~40°, 高さオート)。入力不可のためカメラ自由移動/別角度は不可。A/Bは別ゲームセッション(AI進行)のため、厳密に同一画角にはならず時刻オフセット一致で近似。Crystalは世界固定(0,50,0)。近景は初期/後期の自動ズームの差を利用。
- 黒画面・白飛び・テクスチャ欠落: 無し(両条件でCrystal/Player/WoodenCrate描画, PBRでは背景が暗いがCrystalは視認)。

== 3. 客観統計(1280x720の中央領域サンプル, 一致ペア) ==
   pair      meanLum        std(contrast)   sat      bright>220
  s1  L=102.9  /  P= 51.7    30.4 / 33.8    .063/.095   1279/1214
  s2  L=102.3  /  P= 50.4    30.1 / 31.7    .067/.098   1187/1034
  s3  L=101.9  /  P= 51.0    29.1 / 32.6    .068/.088   1034/1125
  s4  L=102.4  /  P= 50.2    29.9 / 31.2    .066/.093   1162/993
所見(客観): PBRは**平均輝度が約半分(L=102→P=51)**=環境/背景ごと大幅に暗い。同時に**彩度が有意に高い(P .09 vs L .06)**=色はより濃縮。PBRはローカルコントラストやや大(std 31-34 vs 29-30)。maxLum=255両者(一部飽和)、bright>220は同程度かPBR側がやや少。
== 主観評価(要人手確認) ==
  - Lambert: Crystalは淡い/乳白の明るい青、平坦でソフトな陰影、面境界がぼやける。
  - PBR: Crystalは**より濃いティール色、面エッジが明瞭、facet境界にspecular縁光**が現れより宝石的/立体感が高い。ただし画面全体が暗い(下の制約)。結晶各面の判別しやすさはPBRが上、明るさ/見やすさはLambert。

== 4. 暗さの主因(推定・未修正) ==
  PBRはprobeの`--pbr-probe`が持つReinhard+gamma tonemapをgame側へ移植していない(night20方針=linear HDRのまま既存blit任せ)。game側blitがtonemap/gamma補正を足していない領域で、PBRパスが概ね暗く見える。これは既存実装状態であって今回変更しない(制約)。

== 5. アセット調査(Crystal/SmallCrystal共有, data/Game/Models/Object/*.fbm) ==
  存在: Crystal_1_AlbedoTransparency.png / Crystal_1_Emission.png / **Crystal_1_Normal.png(在庫)**。
  **無し: Roughness Map / Metallic Map**(FBXに同梱なし)。
  ロード: `NativeTextureCache.cpp`はDIFFUSE(:212)/EMISSIVE(:214)/DIFFUSE_ROUGHNESS(:220)/METALNESS(:222)のみ読取。**aiTextureType_NORMALSは読んでいない**。
  シェーダ: PBR PS(`GameRender.cpp` kPsPbrCode)は頂点world normal(`o.nrm=normalize(mul(float4(i.nrm,0.0),model))`)のみ使用、**tangent/TBN/normal mapサンプリング無し**。
  →**Crystal_1_Normal.pngは存在するが、現在PBR経路では読み込まれず使用されていない**(在庫≠使用中)。rough/metalはFBX factor無し→scalar(rough=0.350/metal=0.000) substitute。

== 6. ログ証跡(両条件で登録は完全一致=差は描画経路のみ) ==
  A/B両ログ: Crystal.fbx handle=4 / SmallCrystal.fbx handle=5、texRough=''->0 texMetal=''->0、rough=0.350 metal=0.000 amb=0.350、`first pass entries=15 cam=1 rt=1 dsv=1 1280x720`。→A=Bでアセット読込/登録同一、差は`--native-pbr`による`DrawPbr`/`DrawMaterial`切替のみ。
  logs/配下に各条件の e4_native_models.log / e4_textures.log を保存。

== ファイル対応 ==
  A_Lambert_s1..s4.png = Lambert(起動+4/8/14/22s)
  B_PBR_s1..s4.png     = PBR(同オフセット)
  Zref_gizmo_ON_overlay.png = overlay有(参考/F5失敗) / Zref_gizmo_OFF_via_ini.png = iniでgizmo消(PBR参考)
  logs/* = 起動条件別のnative実行ログ
  起動条件(両A/B共通): Release, data/Game.iniを撮影時GUIEditor/ShowGrid/ShowFPS=False(撮影後復元), --scene-cycle=1, cwd=repo root
