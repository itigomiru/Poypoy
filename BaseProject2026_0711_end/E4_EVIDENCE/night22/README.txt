E4 全体回帰テスト 証跡マニフェスト — night22 (2026-12-11)
目的: E4-F/E4-G実装後の現状態を統一基線として記録。以後のCrystal PBR改善前の回帰判定基準。
厳守: ソース/アセット/フラグ既定値/完了条件/E6案A/E3凍結の変更なし・GameOver devフック追加なし・git commit/push なし。実行のみ実施。

== ビルド結果 ==
- Debug : 警告0 / エラー0 (E4変更TU=NativeModelRegistry/GameRender/NativeTextureCache を強制再コンパイルしても 警告0・エラー0)
- Release: 警告3 / エラー0。警告は全て RenderProbe.cpp の既存警告(新規0):
    C4476 @604 snprintf '%=' 形式  /  C4189 @853 'cA' 未参照  /  C4189 @854 'cB' 未参照
  E4変更ファイル(NativeModelRegistry/GameRender/NativeTextureCache)からの警告=0(新規警告なし)。

== 実施方法 ==
各組合せ: 起動→boot 18s→SPACE(InGame遷移)→スクショ→Kill→ログコピー(プロセス停止後=ロック解除)。
スクショ: PrintWindow(0x2, 1920x1080)。ReleaseはSPACEでInGame遷移有効。DebugはSPACEでデバッグシーン選択ダイアログが開くためスクショは主/boot状態(下表注)。
ログ: プロセスがfopen("at")で掴むため、読取/Copyは必ずKill後。

== err注釈(重要) ==
ログ内の "err" カウントは全て**誤検知/既存の想定動作**。真のエラー=0:
- native_models の "err=ReadFile: Unable to open file ...fbx" = 旧 .mv1/.x(Stage00.mv1, data/System/Cube.x, Primitive/Ring.x)にFBX同梱がなくnative側が意図的にskipする経路。
- textures の "err=2" はパス内の単語 "**Terrain**"(T-err-ain)の文字列一致。
- 実測: 各パスは "first pass entries=13..17 cam=1 rt=1 dsv=1" まで正常到達。クラッシュ0。

== フラグ組合せマトリクス(全10・両ビルド) ==
凡例: O=当該nativeサブシステムがログ出力(動作) / -=absent(既定OFF) / PASS=生存・Responding・非クラッシュ
   combo                                 flags                                             Debug                Release
 01 default                            (none)                                            PASS all=native absent  PASS all=native absent(既定OFF確認)
 02 nm                                  --native-models                                   PASS models O tex O     PASS models O tex O
 03 nm_pbr                              --native-models --native-pbr                      PASS models O(texRough=''->0 rough=.350 metal=0) PASS 同
 04 sk                                  --native-skinned                                  PASS skinned O(err0)      PASS skinned O(err0)
 05 nm_sk                               --native-models --native-skinned                  PASS models O skinned O   PASS models O skinned O
 06 nm_sk_pbr                           +pbr                                              PASS models+skinned       PASS models+skinned
 07 nm_eff_af                           --native-effects --e1-autofire                    PASS models O eff O       PASS models O eff O
 08 nm_pbr_eff                          models+pbr+effects                                PASS models+pbr+eff       PASS models+pbr+eff
 09 nm_sk_pbr_timer                     +--native-timer                                   PASS all O                PASS all O
 10 nm_sk_pbr_input                     +--input-backend=native                           PASS all O                PASS all O
WS: Debug 280(default)〜614MB, Release 180(default)〜517MB。全combo応答維持・非クラッシュ。

== 描画確認(Release=実画面) ==
- Release_03_nm_pbr_*.png: InGame表示(HUD TIME/PBR:on/3×60)。黒画面・白飛び・欠落なし。Crystal(半透明緑)/WoodenCrate(茶)/Player 表示確認。Moonは空側で本俯瞰フレーミング外(登録のみ確認 h1)。
- Release_02_nm_*.png: 同一InGame・HUD "PBR: off"(Lambert経路)。Crystal/WoodenCrate表示。Lambertでは一部物体がフラット白、PBRではシェーディング/半透明描画=両経路の視差。
- 注: 画面にJoltコライダの緑カプセル+グリッド(gizmo)が多数重なり結晶の微細な陰影差は判別困難。清視A/B(専用房ずみ)は前phaseの .tmp/kilo/shots/e4p2c_lambert・e4p2f_pbrdefault だが、tmpクリーンアップで**現存しない**。基線A/Bはこのrunの 02_nm(Lambert) vs 03_nm_pbr で自己完結。

== Lifetime/長時間 ==
- nm+pbr InGame 60s: WS=180.4MB, Private=352.9MB **完全フラット(増減0)**、Responding=True 全サンプル → リーク・ハングなし。
- nm+pbr Title 74s: WS 181.4→181.5MB フラット。
- nm+sk --scene-cycle=20 約55s: 応答True・ws 506.8MB・非クラッシュ。Title↔InGameを7サイクル clean 遷移。e4e_scene.log: "change->InGame live=0"(InGame側で解放), "change->PoyPoy_Title live=5"(Title側で安定5), left=19..5 と単調減少(巻き戻しエラーなし)→ native skinned のlive/free管理は健全。

== probe再確認(Release・過去値との差) ==
- --pbr-probe   : specRatio=2.774306 highlightOK=YES → night20と同値(差分なし)
- --dx11-skin-probe: SKIN_PROBE PASS coverageDiff=0 centroidMove=5.4px CTL_CHECK(speed1/2/loop/pause/clip/fade)=1 clips=4 → PASS
- --dx11-loop   : frames=300 DX11_LIVE PASS fpsAvg=1363 fpsMin=48 → PASS
- --dx11-coexist: 12s 生存 Responding=True ws192MB 非クラッシュ(probe statusファイル無し=ゲーム起動型のためプロセス安定性で判定)

== 未検証(推測PASSにしない) ==
- GameOver→Title のnative経路: **未検証**。--scene-cycle は Title↔InGame のみ。GameOverを通すコード/devフックは今回追加禁止のため検証できず。
- Moonの画面内実表示: 本runの俯瞰フレーミングでは未確認(モデル登録のみ確認)。
- Crystalの清視A/B(無gizmo・複数カメラ): 既存tmpショット喪失、今回専用撮影未実施 → 未検証(品質改善前taskで撮影推奨)。
- Crystalのrough/metalマップ: FBX未同梱(texRough=''->0 texMetal=''->0)→ scalar dielectric(rough=.350 metal=0) substitute。WoodenCrateはFBX factor rough=0.500 読出成功=factor経路は機能証明済。

== ファイル命名 ==
<ビルド>_<comboindex>_<label>_<shotIdx>.png        例: Release_03_nm_pbr_3.png
<ビルド>_<comboindex>_<label>_<logname>.log.txt    例: Release_03_nm_pbr_e4_native_models.log.txt
comboindex: 01_default 02_nm 03_nm_pbr 04_sk 05_nm_sk 06_nm_sk_pbr 07_nm_eff_af 08_nm_pbr_eff 09_nm_sk_pbr_timer 10_nm_sk_pbr_input
