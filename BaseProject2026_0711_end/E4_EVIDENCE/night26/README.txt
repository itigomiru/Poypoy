E4-H Crystal 静的PBR tangent-space Normal Map 実装・検証 記録 — night26 (2026-12-11)
目的: night20(E4-G)の静的PBRに接線空間normal mapを実配線し、Crystalの詳細/凹凸深度をA/Bで検証する。
対象=静的PBR(--native-pbr系列)のみ。Lambert/SkinnedRenderer/全nativeフラグ既定値=無変更。
非対象: E3/E6/ゲームロジック/衝突/アニメ/アセット内容。commit/push/branch無し。二重device/swapchain無し。

== 1. 実装(4ファイル・loader/描画のみ) ==
- GameRender.{h,cpp}
  * LoadMesh: assimp `aiProcess_CalcTangentSpace` 追加。頂点毎に**Gram-Schmidt**直交化
    (N⟂T, B⟂N, B=cross(N,T)基準)。assimp由来のUV軸=albedoサンプリングと同一系なので
    normal mapの上下/左右アライメントがalbedoと保証される(符号の実験的フリップは不要だった)。
    退化接線(モデル退化)は面毎補正+最終ガード(退化時T=orth(N))。
  * VBへ tangent(3)/bitangent(3) を**インターリーブ**保存: GameMeshVert 32B→56B。
    既存 m_layout(位置/法線/UV)はプレフィックス互換で無変更=skinned/従来パス非影響。
  * tangent専用静的PBR変換: kVsTbnCode / kPsPbrTbnCode + m_vsTbn/m_psPbrTbn/m_layoutTbn(Initで
    best-effort compile、失敗時null→flat pathへ自動フォールバック)。normal texture=t4スロット。
  * DrawPbr(..., ID3D11ShaderResourceView* normalSrv=nullptr): nullptr=**従来flat-normalパスとビット同値**。
- NativeTextureCache.{h,cpp}: MaterialTextures.normalSrv追加。LoadFromMaterialが
  `aiTextureType_NORMALS` を読込(このassimpビルドではFBX"NormalMap"層=NORMALSとして露出=実行ログ実証)。
  `aiTextureType_HEIGHT` をfallback。
- NativeModelRegistry.cpp: MatData/TransEntryへnormalTex配線(opaque/transparent両キュー)。
  devトグル **--native-pbr-nonormal** = PBRパス内でnormal map off相当(検証A/B専用。既定=使用)。

== 2. アセット実測(捏造無し) ==
- Crystal_1_Normal.png = **4096x4096 / 24bppRGB(alpha無し)**。場所=.fbmのみ
  (Crystal.fbm / SmallCrystal.fbm 共有=同一ファイル)。
- 解決パス(実行ログ): `RPG CRYSTALS\SHARED TEXTURES\Crystal_1_Normal.png` → `Crystal.fbm\Crystal_1_Normal.png` load OK。
- Player1.fbm/NormalWizardBody.png もキャッシュは読込(`texNormal->1` 計3)だが
  **skinnedパスはnormal map未使用=描画無変更**(R4bでnonormalでもtexNormal=3なの/loaderのみでdispatchがoffのため)。

== 3. TBN/normal map向きの判定根拠(外観推測ではない) ==
- albedo/normal/emissiveは同一UV+同一loaderで上下反転無く正描画 ⇒ assimp由来UV軸=VB軸=サンプリング軸。
- assimpのT=+U方向/B=+V方向由来(CalcTangentSpace仕様) ⇒ texture green=Y-up(OpenGL convention)前提、
  PS側 decode: n=Sample(t4)*2-1; n=normalize(T*n.x + B*n.y + N*n.z) where B=cross(N,T)。
- 視覚裏付け(下4節): bumpが面を跨いで**連続** = TBN向き/符号が一貫(seam/反転無し)。
  向きを誤れば facet毎に凹凸が反転/分断する=観察されず。

== 4. 撮影条件(正直記録) ==
- Release exe, cwd=repo root, --native-models --native-pbr [--native-pbr-nonormal] --scene-cycle=8
  (scene-cycle=InGame自動遷移dev probe=既存flag、ゲーム本編変更無し)。
- 撮影時刻=遷移後22sと36sの2枚/設定(同じラン内・同機)。
- **同一カメラは不可能**: InGameカメラはプレイヤー追従で毎ラン漂移(夜23既知)。
  ⇒ X/Mペアは**同一セッション内での相対比較**(絶対ピクセル差分ではない)として記録。
- gizmo/grid/frustum/FPS= Game.ini [System] GUIEditor/ShowGrid/ShowFPS=False で非表示化、
  **撮影後に git checkout で完全復元(git diff empty 確認済)**。
  *教訓: 最初の復元を Set-Content -Encoding ASCII で行ったところ **Shift-JISコメントが文字化け**。
   `git checkout -- data/Game.ini` で修復。以後 ini はバイト-safe編集か git checkout 復元が必須。*
- per-region数値統計(結晶領域teal mask等)は本夜のPS LockBitsスクリプトバグで**未採番**。
  視覚+ログを主証とする(次夜にスクリプト修正で補足可=正直記録)。

== 5. 結果(視覚A/B) ==
- X35(nonormal・amb0.35) vs M35(normal・amb0.35): 同一Crystalが
  **flat facet(稜線鋭利・面の色ムラ無)→ 連続bump陰影(稜線上に微陰影・面内で陰影が連続)** へ変化。
  crops/の3x拡大で**面跨ぎで凹凸が連続**(seam/反転/分断なし)。
- X55/M55(amb0.55)も同じ傾向(夜25の第1候補値で詳細確認用)。
- 破綻無し: black hole/NaN/白飛び/縁反転sparkle 観察せず。
- ログ(X35/M35/M55/X55_native_models.log.txt): `texNormal->1`×3解決、draw entries/first pass=
  R3b/R4b準拠で normal on/off 両方 err=0・first pass 1。

== 6. 回帰(すべてRelease・logs/に生ログ) ==
  combo                                   結果
  R1 default(全flag off)                  Responding・nativeログ無し(inert正常)
  R2 nmのみ                               Responding・normal cacheのみ作動(静的描画=PBR offなのでflat)
  R3 nm+pbr                               Responding(Title停留)
  R3b nm+pbr+scene-cycle=8                InGame first pass=1, texNormal=3, err=0 (normal ON描画)
  R4 nm+pbr+nonormal                      Responding(Title停留)
  R4b 同+scene-cycle=8                      InGame first pass=1, texNormal=3(loader動・dispatch off), err=0
  R5 nm+pbr+sk+fx                         Responding
  R6 全flag(input=native/timer)+sc=20       Responding・終端 `live=0 slots=5 free=5` 均衡(skinned)
  R7 longrun 60s                            WS=629/624/625MB **平坦=リーク無し**・Responding=True
- ビルド: Debug/Release **0 errors**(警告3=既存RenderProbe C4476/C4189×2、night26変更ファイルに新規警告無し)。
- Game.ini: git diff **empty**(HEAD復元)。code変更=上記4ファイル(既存E4系列ファイル群内)。

== 7. 成果物一覧 ==
  X35_1/_2.png  M35_1/_2.png  X55_1/_2.png  M55_1/_2.png   = A/B撮影(1280x720・同ラン内ペア)
  crops/X*_1_crop.png (3x拡大)                             = facet vs bump の比較拡大
  logs/X*_native_models.log.txt                             = 撮影ランのnative出力
  logs/R2~R6_*.log.txt / R7_*.log.txt                       = 回帰・60s longrun生ログ

== 8. 厳守(今回) ==
  commit/push/branch無し / 二重device・二重swapchain無し / E3凍結(再実装・再調査無し) /
  ゲームロジック・衝突・アニメ・アセット(内容)変更無し(接線生成=loader処理のみ) /
  全nativeフラグ既定OFF維持(--native-pbr-nonormal はdev検証専用flag) / テスト緩和無し /
  新E工程番号なし(E4系列内のE4-HとしてPLAN記載)。
