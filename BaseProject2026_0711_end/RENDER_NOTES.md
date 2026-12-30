# 描画のしくみメモ

DXライブラリの描画を DirectX 11 の自前描画へ移したときの記録を、今のコードに合わせてまとめ直したもの(2026-12-30)。
元の `RENDER_MIGRATION_PLAN.md` と `E3_PRESENT_INVESTIGATION.md` は、Git の `dae905d` で読める。日付ごとの経緯は `CHANGELOG.md` にある。

## 今の状態

**DXライブラリと自前のDX11描画を、1つのデバイスで一緒に使っている。** DXライブラリを完全になくすことは、当面の目標にしていない。

| 機能 | 担当 | 場所(`src/System/Graphics` など) | 前の描画に戻す引数 |
|---|---|---|---|
| 動かないモデル | 自前 | `NativeModelRegistry`、`GameRender` | `--no-native-models` |
| 動くモデル | 自前 | `NativeSkinnedRegistry`、`SkinnedRenderer` | `--no-native-skinned` |
| 質感(PBR) | 自前 | `PbrShading.h` | `--no-native-pbr` |
| クリスタルと床の質感 | 自前 | `SurfaceShading.h` | `--no-native-surface` |
| 影 | 自前 | `NativeModelRegistry` | `--no-native-shadow` |
| 空からの光(IBL) | 自前 | `EnvironmentIBL` | `--no-native-ibl` |
| 明るさの変換(トーンマップ) | 自前 | `Tonemap` | `--no-native-tonemap` |
| エフェクト | 自前 | `NativeEffects`、`ParticleManager` | `--no-native-effects` |
| 文字とUI | ImGui | `src/Game/PoyPoy_UIDraw` | `--ui-backend=dxlib` |
| 3Dのデバッグ線 | DXライブラリ | `DebugDraw3D` | (`--native-dbgdraw` で自前。下の注意を読む) |
| ウィンドウ、デバイス、画面への表示(`ScreenFlip`) | DXライブラリ | `src/WinMain.cpp` | - |
| 当たり判定 | DXライブラリ(MV1) | `ComponentCollision*` | - |
| アニメーションの進み具合 | DXライブラリ(MV1) | `Animation.cpp` | - |

- モデルは `.mv1` と、同じ名前の `.fbx` の両方を使う。当たり判定と大きさは `.mv1`、見た目は `.fbx` から取るので、**片方だけ消したり差し替えたりしない。**
- `.fbx` だけのモデル(木箱など)も表示できる。
- Effekseer 本体は使っていない。`.efkefc` の中身は読まず、`NativeEffects::LoadPreset("名前")` で選ぶ設定で描く。

## 1フレームの描画の順番

1. シーンを HDR の描画先に描く(`Scene::Draw`)
2. 自前のモデル(`NativeModelRegistry::DrawPass`)
3. デバッグ線(`DebugDraw3D::Flush`)
4. エフェクト(`NativeEffects::DrawPass`)
5. トーンマップで画面へ写す(`Tonemap::Blit`)
6. ImGui
7. `ScreenFlip`

自前の描画は5より前に入れる。5のあとで画面へ直接描くと、表示が壊れたことがある。

## 守ること

- デバイスとスワップチェーンを2つ作らない。DXライブラリの物を借りる。使えるのは `DxLib_Init` から `DxLib_End` まで。
- 自前の描画の前に `RenderVertex()`、後に `RefreshDxLibDirect3DSetting()` を呼ぶ。DXライブラリは描画をためているので、省くと順番や設定が崩れる。
- ブレンドや深度などの設定は、描画する側で毎回自分で決める。前の設定が残っている。
- DXライブラリ経由で使うテクスチャの番号は 0〜2 だけ。3以上は落ちる。
- 定数バッファの b4、b10、b11 はエンジンが使っている。b5 はエフェクトが周りを照らす光(`NativeLights`)と地面の明るさで使っている。
- 毎フレーム形が変わる物(炎、稲妻)を光源にしない。地面がちらつく。代わりに `NativeEffects::DrawLight` で、強さが一定の光を1つ置く。
- 見た目の強さは起動引数で比べられる: `--fx-light=`(照り返し、初期値2)、`--ground-tone=`(地面の明るさ、0.42)、`--bloom=`(にじみ、0.8)。
- 行列は転置してから渡し、シェーダーでは `mul(v, M)` と書く。
- ImGui の背景に描くときの座標は、画面全体での位置。`ImGuiViewportOrigin()` を足す。
- キューブマップなどの初期データは「面ごとに、全部のミップ」の順(`ミップ + 面 × ミップ数`)で並べる。

## 残っている問題

### `--native-dbgdraw` を付けると試合画面が黒くなる
- 初期設定では使わないので、ふつうに遊ぶぶんには影響しない。2026-12-09 に調査をやめ、そのままにしている。
- トーンマップと同時に使うとシーンが黒くなる。試合画面では単独でも黒くなった。
- 確かめたこと: 書き込み先は正しい画面だった。深度の設定も、正常なときと同じだった。ImGui を止めても黒い。
- 原因は分かっていない。DXライブラリがためた描画と順番が入れ替わっている、という推測だけがある。
- 調べ直すときの注意: 途中の画面を読み出すと、それだけで描画の順番が変わり、結果が毎回違った。読み出した値だけで判断しない。

### 当たり判定の Jolt への移行
- `USE_JOLT_PHYSICS` は無効のまま。ゲーム側で有効にしたとき、レイが何にも当たらなかった。
- 単体の試験(`--jolt-probe`)では箱も月面も当たっている。続きをやるなら、ゲーム側との違いから調べる。

### DXライブラリを完全に外すなら
- 当たり判定、アニメーション、ウィンドウと画面表示の3つを、先に置き換える必要がある。

## 解決した問題(同じ間違いをしないために)

- **IBL を使うと、ときどき落ちる**: 一度「NVIDIA のドライバの問題」と結論を出したが、間違いだった。本当の原因は、キューブマップの初期データの並び順。ドライバが範囲の外を読んでいた。`CHANGELOG.md` と `PROGRESS.md` の古い記述にある「ドライバレベル」は誤り。
- **クリスタルが白すぎる**: 自己発光が原因ではなかった。明るい面に単純な光の計算を重ねていたのが原因で、PBR にして直した。

## 確認用の引数

- `--dx11-logs`: `e4_*.log` などの診断ログを、起動したフォルダーに書き出す(Git には入らない)。
- `--jolt-probe`、`--pbr-probe`、`--particle-probe` など: 機能を1つだけ試す。結果は `*_status.txt` に出る。見終わったら消してよい。
- 見た目を変えたときの確認手順は、ルートの `CLAUDE.md` にある。
