# RENDER_MIGRATION_PLAN — Stage4 DxLib描画→DX11移行計画

作成: 2026-12-08 (調査完了、実装未着手)
前提: Stage4 Step3 完了(`SkinnedMesh`/`AnimationController`/`SkinnedRenderer`/`GameSceneObject`/`GameRender` が `System/Graphics` に存在し、`--dx11-game`/`--dx11-loop`/`--dx11-skin-probe` PASS)。

---

## 1. エグゼクティブサマリ

- **エンジン3D経路は「DxLibのDX11上に建ったカスタムレンダラ」**。デバイスは `DxLib::GetUseDirect3D11Device()/DeviceContext()`、テクスチャは `LoadGraph`→`GetGraphID3D11Texture2D()` で借用。最終ジオメトリ提出は DxLib MV1 API(`MV1DrawFrame`/`MV1DrawTriangleList`)と `DxLib::DrawPrimitive2DToShader`(トーンマップ)。→ **Device二重生成は不要。DxLib device/RTV/DSVを借用する共経路が正**(エンジン自体が既にこれをやっている)。
- **純nativeなDX11スタック**(`GameRender`/`SkinnedRenderer`/`ParticleSystem`/`TextureLoader`)はDxLib非依存で完成・検証済みだが、現状probe専用。
- **実ゲームのDxLib依存重心**: ①モデル/マテリアル/アニメ= MV1(Handle) ②衝突=MV1 polygon collision(`ComponentCollision*` 約1500行。Jolt側はクエリ無ヒットで**未解決**) ③HUD/タイトル文字=`DrawString`/`DrawFormatString`(A類・孤立・小) ④入力=`GetHitKeyStateAll`/`GetJoypadDirectInputState`/`GetMouseInput`(C類・代替未実装) ⑤ウィンドウ/メッセージ/flip=WinMain(DxLib所有hwnd)。
- **推奨順序**: 共生存実験(E0)→文字/HUD(E1)→debug draw(E2)→トーンマップnative化(E3)→モデル経路(E4、**衝突/シャッディングの決断ゲート**)→入力native化(E5)→flip/ウィンドウ(E6)→旧経路整理(E7)。E0〜E3は既存描画の削除を伴わずフラグで切替可能。

---

## 2. 現状フレーム構造(実コード根拠)

`src/WinMain.cpp:266-308` メインループ:

```
ProcessMessage()/CheckHitKey(ESC)/IsProcEnd()      [DxLib/C]
SystemBeginFrame()                                 [CPU計測のみ SystemMain.cpp:572]
SetRenderTarget(GetBackBuffer(),GetDepthStencil()) [native RT切替 WinMain:271 → Render.cpp:143]
ClearColor/ClearDepth                               [native RTV/DSV clear WinMain:272-273]
clsDx()                                             [DxLib 2D clear — native clearと重複・冗長 WinMain:275]
Input{Key,Pad,Mouse}Update()                       [DxLib入力 Input*.cpp]
ImGuiUpdate()                                      [imgui_impl_win32+dx11 NewFrame ImGui.cpp:218]
GameUpdate()                                       [空 WinMain:288 GameInstance.cpp]
SystemUpdate()                                     [delta/シーン更新 SystemMain.cpp:347]
Effekseer_Sync3DSetting()/UpdateEffekseer3D()      [stub空 EffekseerStub.cpp]
GameDraw()                                         [空 GameInstance.cpp:25]
SystemDraw()                                       [実描画ドライバ SystemMain.cpp:498]
DrawEffekseer3D()                                  [stub空 ← 実FX後継の予定地]
ImGuiDraw()                                        [native imgui描画+RefreshDxLibDirect3DSetting ImGui.cpp:249,267]
SystemEndFrame()
ScreenFlip()                                       [DxLib present WinMain:307]
```

`SystemDraw()`(`SystemMain.cpp:498-544`)詳細 = **HDR/ToneMappingの全体**:
1. `SetRenderTarget(texture_hdr_, GetDepthStencil())` + `ClearColor` — HDR R16G16B16A16 は `SystemInit`(SystemMain.cpp:338)で**native生成**
2. debug grid: `DxLib::DrawLine3D`(513-524、show_grid時) ← **HDRバインド中にDxLib描画**(DxLib側は自分のターゲット管理。位置が怪しい=現状は動いているが記録上の要注意点)
3. `Scene::Draw()`(528) → シーン内オブジェクト描画(ComponentModel経由→DxLib MV1 draw)
4. `SetRenderTarget(GetBackBuffer(), GetDepthStencil())`(535)
5. `CopyToRenderTarget(backbuffer, hdr, ps_tonemapping)`(538) → `Render.cpp:248-330` → **`DxLib::DrawPrimitive2DToShader`(全屏triangle) :326** ← トーンマップ実体=DxLib
6. `ShowFps()`(542)=imgui(native)

**共生存の既存メカニズム(移行の生命線)**:
- `RenderVertex()`(`Render.cpp:158`)— native RT切替**前**にDxLibの保留プリミティブをflush
- `RefreshDxLibDirect3DSetting()`(`ImGui.cpp:267`)— native描画(imgui)**後**にDxLib状態復元
- → **順序原則**: DxLib描画→native RT切替→native描画→DxLib状態戻す。imguiは毎フレーム既にこれを成功させている(共生存実績)。

---

## 3. DxLib依存のA/B/C分類(全量棚卸し結果)

### A: 描画専用(置換容易・ロジック通過なし)
| 箇所 | API | 用途 |
|---|---|---|
| `src/Game/PoyPoy_UI.cpp` (125-229) | `DrawString`/`GetDrawStringWidth`/`SetFontSize`/`DrawRoundRect`/`DrawCircle`/`DrawOval`/`DrawLine`/`LoadGraph`/`DrawExtendGraph`(顔アイコン)/`DeleteGraph`/`GetColor` | ゲームHUD(タイマ/プレイヤーパネル) |
| `src/Game/PoyPoy_Title.cpp:49-56` `PoyPoy_GameOver.cpp:48-50` | `SetFontSize`/`DrawFormatString`/`GetColor` | タイトル/ゲームオーバー文字のみ(3Dステージ自体はエンジンComponentModel=MV1) |
| debug系統 | `DxLib::DrawLine3D`/`DrawSphere3D`/`DrawCapsule3D` | `SystemMain.cpp:513-524`(grid), `Frustum.cpp:98-140`(renderDebug), `ComponentCollision*.cpp`(多数), `ComponentPhysics.cpp`(多数), `Scene.cpp:1576`(picker ray), `PoyPoy_Bomb.cpp:174` | デバッグ可視化のみ |
| `clsDx()` `WinMain.cpp:275` | — | 冗長(直前にnative clear済) |

### B: 描画+ロジック混在(置換=移行本体)
| 箇所 | DxLib依存 | ロジック側影響 |
|---|---|---|
| `Model.cpp`(260-406ほか) | `MV1DrawFrame`/`MV1DrawTriangleList`/`MV1SetUseOrigShader`/`SetUseVertexShader/PixelShader`(ネイティブD3DCompileで生成しDxLibハンドル登録`Shader.cpp:133-139`)/**velocity stream-outだけnative** | `.mv1`アセット(Handle)。マテリアル/メッシュ分割/ボーン(`MV1GetFrameLocalWorldMatrix`)=ロジック側多用 |
| `ResourceModel.cpp`/`Animation.cpp` | `MV1LoadModel`+async、`MV1AttachAnim`/`MV1SetAttachAnimTime`(ブレンド) | **アニメデータはMV1内部**→native化には`SkinnedMesh`+`AnimationController`への変換(アセット変換 or FBX直読) |
| `ComponentModel.cpp` | 描画委譲+ノード introspection(`MV1SearchFrame`/`MV1GetFrameLocalWorldMatrix`) | `ComponentTargetTracking`(ボーン上書き)、当たり判定ノード参照 |
| `ComponentCollision*.cpp`(約1500行) | `MV1CollCheck_Line/Capsule`+`MV1_REF_POLYGONLIST`+`Segment_Triangle_Analyse` | **ゲームロジック本体**(キャラクター/アイテム当たり)。**Jolt移植はクエリ無ヒットで未解決** |
| `ComponentCamera.cpp` | `SetCameraViewMatrix/SetupCamera_ProjectionMatrix`(DxLib FF)+**b10 cbufferにnative行列供給済み(63-79)** | 行列自体はhlslpp/native(`lookAtLH/perspectiveFovLH` 106-107) |
| `Texture.cpp` | `LoadGraph`(+async)/`GetGraphID3D11*`/`CreateGraphFromID3D11Texture2D` | RTテクスチャはnative生成→DxLibへミラー。ファイル読込=DxLibデコーダ |
| `Render.cpp` | `DrawPrimitive2DToShader`(トーンマップ/blit)+`SetUseTextureToShader(slot0-2のみ、≥3はクラッシュコメント)` | clear/RT/viewportはnative。`RenderVertex()`=DxLib保留flush |
| `Shader.cpp`/`ConstantBuffer.cpp`/`LightManager.cpp`/`ComponentFilterFade.cpp` | `CreateShaderConstantBuffer`/`SetShaderConstantBuffer(b4/b10/b11)` | cbuffer自体のnative化は既知作業(軽量) |
| `Scene.cpp` | `MV1SetupCollInfo`+`MV1CollCheck_Line`(editor picker 1585)、hwnd関連 | シーン管理自体はnative |
| `WinMain.cpp`(init/flip) | `DxLib_Init`/`ProcessMessage`/`ScreenFlip`/camera既定247-248 | 最終工程 |

### C: ゲームロジック/入力/更新専用(置換対象外 or 後段)
| 箇所 | DxLib API | 備考 |
|---|---|---|
| `InputKey.cpp:73` | `GetHitKeyStateAll` | フレームカウンタ等自前。`KEY_INPUT_*`定数が多数の呼び出し元 |
| `InputPad.cpp:45-63` | `GetJoypadNum`/`GetJoypadDirectInputState`(`DINPUT_JOYSTATE`) | 型が呼び出し元ヘッダへ漏洩 |
| `InputMouse.cpp` | `GetMousePoint`/`GetMouseInput`/`SetMousePoint`/`SetMouseDispFlag` | `DebugCamera`も直読 |
| `SystemMain.cpp:70-74` | `GetNowSysPerformanceCount`(delta_time源) | QueryPerformanceCounterで代替可 |
| `Precompile.h:59,98-105` | `#include DxLib.h`+`GetColor()`色定数 | 全TUがDxLib参照可能(移行は定数除去から不要だが記録) |
| `VectorMath.h` | 型変換ヘルパのみ | engine `matrix`はXMFLOAT4X4同型(GameSceneObject.h:10) |
| ImGui | hwnd=DxLib所有(`GetMainWindowHandle`)+`SetHookWinProc`チェーン+`RefreshDxLibDirect3DSetting` | フォントはimgui側TTF(consola/meiryo)でDxLib非依存 |
| Effekseer類 | **全stub空(EffekseerStub.cpp)** | ParticleManagerは既定disable |
| `GameInstance` | 全空 | GameDrawに何もない |

### 無DxLib(検証済み・移行資産)
`GameRender`/`SkinnedRenderer`/`SkinnedMesh`/`AnimationController`/`Particle(.cpp)`/`ParticleManager`/`RendererDX11`/`TextureLoader`(GDI+)/`RenderProbe`/各種*Probe — 全てnative+D3DCompile。ただしTextureLoaderは**probe専用使用**。

---

## 4. DX11共有環境の詳細(借用パターンとリスク)

- **Device/Context借用**: `Render.cpp:54-65`(`GetUseDirect3D11Device/Context`をreinterpret)。**AddRefしない生ポインタ**、有効期間は`DxLib_Init`〜`DxLib_End`。→ 新層の`Init(device, ctx)`は DxLib_Init後・ShutdownはDxLib_End前に呼ぶこと(既存GameRender/SkinnedRendererの設計に適合)。
- **BackBuffer RTV/DSV**: RTVは`GetUseDirect3D11BackBufferRenderTargetView()`(DxFunctionWin.h:358)、DSV相当は`GetUseDirect3D11DepthStencilTexture2D()`(359)を自前ビュー化、または`Render.cpp`経由で既存Textureラッパ(GetGraphID3D11*)を使う。**ScreenFlip(Present)はDxLib任せ**でネイティブPresent不要=二重swapchain禁止規則を満たす。
- **HDR RT**: `SystemInit`(SystemMain.cpp:338)でnative `CreateTexture2D`(R16G16B16A16)→`Texture(W,H,fmt)`ラッパ。native描画のHDR書き込みはRT/DSVbindで caller 責任(GameRender系はRTbind非関与=そのまま可)。
- **状態干渉の実績と対策**:
  - DxLibは**保留プリミティブ方式**(`DrawPrimitive*ToShader`系がためて`RenderVertex()`/flipで出す)。native描画を差し込むとDxLib内部のIA/viewport/CBが上書きされ得る → エンジンは`RenderVertex()`(flush)をnative RT切替前に呼ぶ(`Render.cpp:158`)。**規則: native描画前に`RenderVertex()`、native描画後に`RefreshDxLibDirect3DSetting()`(ImGui.cpp:267実績)**。
  - DxLib texture slotは**0-2のみ安全**(`Render.cpp:218`コメント「slot≥3クラッシュ」)。native CB slotはb4/b10/b11をDxLib経由で使用中 → 新層は**独立CB(0番)=PS b0既定**を使う設計上の余地: GameRender/SkinnedRendererはいずれもb0使用 → **DxLib経由b4/b10/b11とslot競合あり**→ b0非衝突の確認はE0で実測(不衝突ならOK、衝突時はslot移動)。
  - `SetDrawMode/SetTextureAddressMode/SetUsePixelShader`(DxLib状態)がエンジン至る所でトグル → native描画は自前のstate set(layout/blend/depth/raster)で自己完結し、呼び出し後にDxLib既定を壊さない(imgui同様の振る舞い)。
- **Viewport/Scissor**: `Render.cpp:171-175` native SetViewport(フル)。新層はviewport非関与(caller設定)— ゲーム統合時はエンジンviewport(=クライアントサイズ)で一致。
- **blend**: エンジンDxLib側blend状態(`SetDrawBlendMode` SceneFps等)はnative描画に伝播する(DX11 state共有) → Particle(加算)のような専用blendはself-set必須(現状Particle.cpp内self-set済み)。

---

## 5. DX11側の対応状況マトリクス

| 機能 | 状態 | 注 |
|---|---|---|
| Device/SwapChain/Present | 二方案: RendererDX11(独立=最終用)/DxLib共有(移行用) | 共存はDxLib共有のみ可 |
| GameSceneObject/GameRender(GameRender::DrawScene含) | 実装・probe PASS | FBX直読(assimp)だが**ゲームは.mv1**→E4でアセット問題 |
| SkinnedRenderer/SkinnedMesh/AnimationController | 実装・PASS | clip/pause/loop/speed検証済。crossfade/mix/root motion未 |
| ParticleManager | 実装(既定disable) | Effekseer置換の予定地 |
| ImGui | native(imgui_impl_dx11 on DxLib device) **実運用中** | 追加実装なし。順序規約のみ遵守 |
| Camera | `ComponentCamera::GetViewMatrix()/GetProjectionMatrix()`(hlslpp=XMFLOAT4X4同型)が供給源就绪 | pickingの`ConvScreenPosToWorldPos`(DxLib)はnative再構築要 |
| RT/DSV/viewport | エンジンbridge(Render.cpp)既 | HDR native |
| Tonemap | DxLib `DrawPrimitive2DToShader` **未native化** | E3(全屏blit shaders=既知、1-2時間規模) |
| Input | DxLibのみ(native代替なし) | E5(GetAsyncKeyState/raw input/XInput/WM_*) |
| Font(日本語) | imgui: meiryo.ttc使用済 / DxLib DrawString: 標準フォント | HUD文字置換はimgui側で可(E1) |
| 2D sprite/shape | 未(imgui背景draw listで代替可) | E1/E2でImGui背景描画list活用 |
| Line/3D debug draw | 未(native line-list VBはprobe実績) | E2 |
| 衝突 | MV1稼働中 / Joltは**クエリ無ヒット未解決** | 決断ゲート(§7) |
| DDS/画像decode | GDI+(PNG/JPEG) | DDS対応=WIC or DXTextureUtil(E4) |

---

## 6. 段階計画

### E0: DX11共有Device上のco-existence実験(最初の一歩・推奨)→ **2026-12-08 完了(実装+検証済)**
- **置換対象: `DrawEffekseer3D()`(現状stub空)**。選択理由: ①**既存描画を一切壊さない**空フック ②ループ位置が `Scene::Draw`(MV1描画+flush済み)後・`ImGuiDraw`(native+Refresh済)前で、**DxLib/native両隣接の実験に最適** ③本来のFX後継予定地=そのまま最終経路に成る ④`ParticleManager`/`GameRender`/`SkinnedRenderer`はdevice/ctx引数のInitでDxLib device直結可(新規クラス最小)。
- **変更対象**: `src/System/Utils/EffekseerStub.cpp`(`DrawEffekseer3D`)、`src/WinMain.cpp`(init/shutdown: DxLib_Init後にGameRender/SkinnedRenderer/PMのInit+Shutdown、`--dx11-coexist`分岐)、小helper(`System/Graphics`に`DxBackbuffer`補助=RTV/DSV取得+bind 程度)。
- **内容(フラグ`:--dx11-coexist` or Game.ini)**: HDR後のbackbufferに `GameRender::Draw(SmallCrystal)` + `ParticleManager::Render`(+option skinned Player1)を `RenderVertex()`→自前state→`RefreshDxLibDirect3DSetting()` の順序で描画。
- **検証**: ①本番起動(タイトル/HUD/3Dステージ/入力/imgui)に無影響 ②`--dx11-coexist`時に結晶+粒子+HUDが**同時**見えますかスクショ差分 ③b0 CB競合有無(結晶色化け=競合の兆候)。playtest: タイトル起動→シーン遷移→HUD表示→入力作動→ESC終了。
- **ロールバック**: フラグ既定off+コード削除のみ。既存経路に構造的変更なし。

#### E0実施結果(2026-12-08 実装・検証済み) — 実装=`src/System/Utils/DxCoexistLayer.{h,cpp}`(WinMain 3行/EffekseerStub 2行/RenderProbe.cppは`WritePngRGBA`をnamespace外へexportしただけ)
- **共存成立(数値+画像)**: 同一フレーム内で `MV1(地形/グリッド/PoyPo)` + `GameRender結晶` + `ParticleManager粒子` + `HUD(タイマ/2P3P4P)` + `imgui(Debug/FPS)` が同時表示。結晶回転・粒子軌道・ゲーム時間進行・シーン遷移(タイトル→Press SPACE画面)後も継続(f=120〜2400=40秒以上)。窓スクショ=`coexist_window_f130/f400.png`(プロジェクト直下)+フック点読取=`dx11_coexist_hook_f120/f600.png`+`coexist_status.txt`(ログ証跡)。
- **順序規約実証**: フック時点(=SystemDraw末尾の`SetRenderTarget(current)`で`RenderVertex()`済)に native draw → 即`RefreshDxLibDirect3DSetting()` → imgui/次フレームDxLib完全無影響(既存imgui実績と同一のメカニズム)。`SetRenderTarget`呼び出しなしでもOM/viewport/scissorはbackbuffer既定値で復元されるが、レイヤ側で明示再bind(自前保障)。
- **CB競合**: なし(実測): PS b0=native描画中だけoursに切替→`RefreshDxLibDirect3DSetting()`でbeforeと同一ポインタ復元。シーンCB(b10)/光源CB(b11)はbefore/after/refreshで一切不変。imgui自前b0バインド(実運用中)と共存成立。
- **共有ビュー**: RTV/DSV=エンジン`GetBackBuffer()->rtv()/GetDepthStencil()->dsv()`と同一(Engineの`SetRenderTarget`が毎フレーム使用)。Device/ContextはDxLib所有(`GetUseDirect3D11*`、二重生成なし)。
- **新事実1(重要・E4設計に直撃)**: **ゲーム本番の3D描画はDxLibカメラ状態を一切使用していない**(フック時`GetCameraViewMatrix/Position`=2D ortho既定eye≈(640,360,-623)のまま)。3D行列は`ComponentCamera`のnative cbuffer(**b10**)経由でシェーダへ供給される。→ native統合のカメラ共有は「b10供給者と同じ行列を使う」こと。DxLib `SetCameraViewMatrix`系(E6除去対象)は描画実体と無関係(現状FF互換のみ)。
- **新事実2**: DxLib backbuffer format=**DXGI_FORMAT_R8G8B8A8_UNORM(28)**(独自RendererDX11 swapchainのB8G8R8A8と逆)。readback/PNG/ピクセル検査はフォーマット分岐必須(`isBgra`フラグ実装済)。
- **残る制約(共存条件)**: フック点のOMバインドはエンジンがbackbufferへ残して来る前提(SystemDraw末尾)。native側はdepth test off/write off(overlay)で開始 — シーンdepthとの共有投影検証はE4(b10カメラ共有)で実施(理由=上記新事実1)。
- **回帰**: `--dx11-game`=DX11_GAME_SCENE PASS、`--dx11-loop`=DX11_LIVE PASS、本番(フラグなし)起動確認、coexist層=フラグ absent時は完全 inert(Init呼び出しなし)。

### E1: HUD/タイトル文字のimgui化(A類)
- 変更: `PoyPoy_UI.cpp`(DrawString/DrawRoundRect/DrawCircle/DrawOval/DrawLine/DrawExtendGraph→ImGui背景draw list+画像=imgui texture)、`PoyPoy_Title.cpp`/`PoyPoy_GameOver.cpp`(DrawFormatString→imgui)。顔アイコン画像: imgui側纹理登録(読み込み: 現`LoadGraph`の座り番=TextureLoader GDI+ or E5。`CreateGraphFromID3D11Texture2D`でimgui textureに転用可)。
- 依存: imgui(実運用中)・TextureLoader。**CB/slot競合なし(純2D)**。
- リスク: フォントサイズ/行間/位置合わせの差異、`GetDrawStringWidth`→`ImGui::CalcTextSize`変換。
- 検証: HUDスクショbefore/after(タイマ位置/色/パネル)/日本語表示/playtest: ゲーム中HUD・タイトル。
- ロールバック: UI実装を二系統(`UI_BACKEND` ini/define)。

#### E1実装前調査(2026-12-08)
- **対象と描画内容**: `src/Game/PoyPoy_UI.cpp`(LateDraw=HUD: `DrawRoundRect`地/枠×3ペア(timer+panel×4), `DrawString`: `{MM:SS}`40px・`TIME`22px・`{n}P`22px・`RETIRE!`22px・HP`{%.0f} / {%.0f}`26px(中央寄せvia`GetDrawStringWidth`+HP比で緑→赤補間), 顔=⚠**`data/Game/UI/face*.png`は実在しない→LoadGraph失敗→常にプリミティブ顔**(丸角矩形+目Circle×2+口Oval+RETIRE時×線4))。`PoyPoy_Title.cpp`: `PoyPoy`@(20,110)*adj 500px + `Press SPACE`60px 1秒点滅。`PoyPoy_GameOver.cpp`: `GameOver`@(20,180)*adj 315px。
- **表示値の取得元(読取のみ・新ハードコードなし)**: `timer_`(自Update内`-=GetDeltaTime()`)、`Scene::Object::GetArray<Character>()`→`GetHP()/GetMaxHP()`(毎フレーム取得済)、`players_[].retire_`、`WINDOW_W/H`、`GetSceneTime()`(点滅)。入力/遷移(`KEY_INPUT_SPACE`→`Scene::Change`)はUIと無関係のまま不変。
- **描画経路**: 旧=LateDraw(SystemDraw内=HDR→tonemap→backbuffer経路)→DxLib描画。新=`ImGui::GetBackgroundDrawList()`(有効期間=NewFrame@WinMain:288〜EndFrame/Render@ImGuiDraw → シーン/E0フック全体が内)→**最終backbufferに直接、tonemap非影響、MV1/GameRender/E0の上に正しくHUD重なり、Debug/FPS=foreground維持**。順序規約変更なし(imguiが自前state→末尾`RefreshDxLibDirect3DSetting()`既存機構のまま)。
- **imgui 1.89.6WIP**(opensource/imgui, vendored): `GetBackgroundDrawList()`○/`ImTextureID`=**`ID3D11ShaderResourceView*`直渡**(imgui_impl_dx11.cpp:284)/`AddText(ImFont*,size,pos,col,txt)`○/`AddRectFilled・AddRect・AddCircleFilled・AddLine・AddImage`○。**`AddEllipseFilled`は本コピーに存在しない**(grep 0件)→口は`AddRectFilled(rounding=高さ/2)`のカプセル近似。`CalcTextSize`はグローバル版にfont引数なし→`ImFont::CalcTextSizeA`を使用。
- **フォント**: 現アトラス=Consolas12+Meiryo16(日本語)のみ→22〜500px HUDは不可。→ImGuiInitに**Meiryo 64px(HUD用)+512px(Title/GameOver用)を追加**(glyph range=Default=ASCII。UI文字列は全部ASCII)。`GetUIFontHud()/GetUIFontTitle()`で公開。DpiEnableScaleFonts併用(DPI100%=無変更)。
- **UI_BACKEND方式**: 実行時コマンドライン(`--ui-backend=dxlib`=旧UI比較用)、**既定=IMGUI**。新`src/System/Utils/UIBackend.h`(header-only、`GetUIBackend()`)。ロジック側は無依存(LateDraw内の分岐のみ)。既存UIコードは削除せず両系統維持。
- **顔画像方針**: png不在のため現状はプリミティブのみ新実装。将来pngが追加された場合=既存`LoadGraph`ハンドル→`GetGraphID3D11Texture2D`(既存使用パターン=Texture.cpp:57)→`CreateShaderResourceView`→`AddImage`(cache、UI::Exitで解放)。TextureLoader(GDI+)二重ローディング不採用(既存リソース管理との整合優先)。
- **色変換**: DxLib `u32`(GetColor)→`GetColor2()`でRGB分解→`IM_COL32(r,g,b,255)`。定数は両backエンド共有(既存COLOR_*をそのまま使用)。

#### E1実装結果(2026-12-08) — 実装・回帰PASS/既知問題1件→**night7 解決済**
- 実装: `src/System/Utils/UIBackend.h`(既定=IMGUI、`--ui-backend=dxlib`=旧経路A/B可)、`PoyPoy_UI.h/.cpp`(IMGUI枝+`drawTimerImGui/drawPlayerPanelImGui/drawFaceImGui`)、`PoyPoy_Title.cpp`/`PoyPoy_GameOver.cpp`(IMGUI枝)、`ImGui.h/.cpp`(meiryo **48px HUD + 256px Title/GameOver限定glyph range**+`GetUIFontHud()/GetUIFontTitle()`)。**CPUゲームロジック/値源/入力/遷移/debug GUIは無変更**。顔=プリミティブ(png不在)、将来png向けSRVキャッシュ+AddImage経路実装済(Exitで解放)。
- ⚠**前提調査の訂正**: 「meiryo 64+512px追加」は**不可** — fork版imguiのフォントアトラスは単一テクスチャ(マルチページ非対応、上限~8.4M px)で超過時**glyphベイクが黙って欠落**(表示破損)。48px+256px(文字列に使う文字のみの限定range、計~4.8M px)で解決。HUD/Title全文字列はASCIIのためDefault range+限定rangeで足ります。
- 検証: Title/InGameパネル+顔+ラベル/HP/GameOver=スクショで表示確認。`--ui-backend=dxlib`回帰=旧UI正常(タイマ可視)。`--dx11-game`=E1後も安定(証跡=`.tmp/kilo/e1_final_*.png`)。
- ~~既知の問題~~ → **night7 解決済(原因確定)**: IMGUI後端でタイマpanel等が左上に出ない。原因=**`ViewportsEnable`環境でimgui bg draw list頂点はスクリーン絶対座標(`dd->DisplayPos`=窓client上端のscreen位置)で解釈される正規仕様**(fork特異性ではなく使用側の誤り)。client相対座標をそのまま渡していたため窓外判定→不可視/左切欠け。修正=`ImGuiViewportOrigin()`(System/ImGui.h、Viewports OFF時(0,0)で両設定正解)+UI/Title/GameOverのIMGUI経路へ適用。検証=タイマ/全パネル/Title/GameOver正位置+全回帰PASS(詳細=CHANGELOG night7)。**恒久教訓**: imgui bg draw list使用時は必ずmain viewport原点(`GetMainViewport()->Pos`)を加算。**調査の罠(記録)**: PrintWindowのビットマップは窓全体(タイトル+メニュー)を(0,0)起点に描画→client起点=(8,31)偏移; DxLib backbuffer textureのstaging readはflip切替で読み先≠現描画先となり全黒(スクショと併用不可、窓rect+probeグリッドで照合必須)。

### E2: debug drawのnative化(grid/colldbg/frustum)
- 変更: `SystemMain.cpp:513-524` grid、`Frustum::renderDebug`、`ComponentCollision*`/`ComponentPhysics` debug draw → native line/sphere/capsule debug layer(新`System/Graphics/DebugDraw.h`: line-list VB + vertex color、単発shader)。
- 依存: DxLib device借用のみ。既存描画非経由。**MV1CollCheck自体は不変**。
- リスク: 低(可視化のみ)。z-test/blendの差異(現状DxLib側stateトグル込み)。
- 検証: F4/F5/F6(debug keys)でgrid/コリジョン表示/playtest: エディタ可視性確認。
- ロールバック: 旧`DrawLine3D`経路をdefineで残す。

#### E2実装結果(2026-12-09) — 実装・検証PASS
- 実装: `src/System/Graphics/DebugDraw3D.h/.cpp`(新規)。line-list VB+vertex color+単発shader(b0=VP、`XMMatrixTranspose(VP)`cbuffer/HLSL `mul(v,M)`=GameRender同規約)、z-test ON/OFF bucket。**既定=旧DxLib経路透過、`--native-dbgdraw`でnative切替**(計画書のdefine案は実行時フラグに変更=単exe A/B可)。Flush=WinMain `DrawEffekseer3D()`後・`ImGuiDraw()`前(恒久§8順序:`RenderVertex()`→自前state→描画→`RefreshDxLibDirect3DSetting()`)。camera=ComponentCamera::SetCameraTransform()のCurrentカメラDxLib設定と同箇所からpush(**b10供給元と同一行列**)。Init失敗時は旧経路へ自動フェイルセーフ。
- 呼出点62箇所置換(引数はDxLibシグネチャ同一/depthTestはFrustum黒のみ`false`): SystemMain grid 5 / Frustum 24+sphere8 / ComponentCollision 1(コメント4) / CollisionLine1 / CollisionCapsule2 / CollisionModel3 / CollisionSphere1 / ComponentPhysics11 / Scene picker1 / Bomb1。Sample系5は対象外。
- ⚠native=wireframeのみ(DxLib sphereのinsideColor塗り非再現=デバッグ可視性の軽微差異)。`--dx11-loop`はframe=480(≈8s)でprobe自己終了code=0=設計上正常。
- 検証: Title(old/native)=地形wire+グリッド+軸gizmo**ピクセル一致**。InGame=grid正位置/capsule wireが結晶輪郭一致/frustum可視。回帰: 既定旧debug✓ `--ui-backend=dxlib`✓ `--dx11-game`✓ `--dx11-coexist`✓ `--dx11-loop`code=0✓。⚠**同時2プロセス起動で第2プロセスがcode=-1で数秒後自己終了=既存挙動**(既定+既定でも再現確認、E2非由来)。A/B比較は単プロセス運用で。証跡=`.tmp/kilo/e2_*.png`。

### E3: ToneMapping blit のnative化(SystemDraw経路)
- 変更: `Render.cpp:248-330`(CopyToRenderTarget/FillRenderTarget/`DrawPrimitive2DToShader`→native fullscreen triangle+`ps_tonemapping`(shader再コンパイル or 既存`data/Shader/*`移植)、`SetUseTextureToShader(slot)`排除、SRV直接bind。
- 影響: **全屏パス**。順序: HDR clear→Scene::Draw(MV1)→backbuffer→blit(native)→imgui。blit後のDxLib stateはimguiが自前state→`RefreshDxLibDirect3DSetting`で最終復元(現状と同等)。
- リスク: ①中(色/露出/gamma一致検証必須) ②`SetTexture(slot0-2)`呼び出し箇所の併用調査(`Render.cpp:218-227`のSRVミラーがDxLib側依存と判明する可能性→blit専用経路なら無関係)。
- 検証: 画面スクショ差分(露出/色)、`--dx11-game`回帰(独立deviceなので影響なし)。playtest: シーン全体の明るさ/粒子/水面(shader)表示。
- ロールバック: `Render.cpp`内に旧DxLib blitを分岐で残す(既定旧→新規)。

#### E3実装結果(2026-12-09) — 実装・単体PASS/**組合せ黒故障→night9 凍結確定(ユーザー承認)**
- 実装: `System/Graphics/Tonemap.h/.cpp`+`SystemMain:539`分岐(`if(!Tonemap::Blit()) 旧CopyToRenderTarget`)。全屏tri+linear/clamp+passthrough(現ps_tonemapping.fx=ACES/gammaコメント済=passthrough)。`--native-tonemap`既定OFF、Init失敗時自動false=旧経路。
- 単体PASS: Title差分=UI動的領域51px/115200(=静的0一致)、InGame単体=全面正常。night9再確認(after_m2.png)。
- **黒故障MODE(凍結)**: `--native-tonemap`+`--native-dbgdraw`同時時=DX面全体黒(imguiのみ表示)。night9の追加診断でnight8の測定解釈を訂正: **blit先の書き込み先=present面そのもの(緑clear診断で画面全体緑)**/bb tex=DxLib bb texと同一・安定/flip時OM状態はm2とm4同一=depth漏泄説棄損/フレーム内readbackはprobe自己汚染で確定根拠不可。**原因はDxLib present内部機構の順序競合(仮説・未断定)**。詳細・事実/仮説分離=`E3_PRESENT_INVESTIGATION.md`(証跡=`E3_EVIDENCE/`)。
- **凍結判断(night9承認)**: 単独成立機能(m2/m3)と未解決の組合せ問題を分離。両フラグ既定OFF維持のままE4へ。DxLib present機構の深掘りは情報源入手時に再開。改善候補=blit後最終ターゲットへのdebug layer描画(順序再構成、未実装)。
- **E4/E5制約更新**: 夜8の「coexist層へのnative追加(E4/E5で同型の二重native)は不可」→**night9実測で弱体化**: gc診断でnative書き込み=present到達を実証済み。制約は「**debug layer nativeとblit nativeの同フレーム共存**」に限定(E4はblit旧経路=既定のままモデルnative化できる=無関係)。

### E4: モデル描画経路のnative化(本命・ゲート付き)
- **ゲート(実装前の決断)**:
  1. **衝突**: MV1 collが壊れない範囲でどうするか(案a: MV1 collだけDxLib残置=モデル描画のみnative。案b: Jolt無ヒットバグfix後に一括)。→ **案aが現実的**: `MV1CollCheck`はhandle参照のみで描画非依存 → **描画native化と衝突のDxLib残置は技術的に独立**。
  2. **シャッディング/マテリアル**: 現状シャドウ/GBuffer/Light signalはMV1内蔵+DxLib shaderバインド(b11 light CB)。native化は①簡易 Lambert/rim(GameRender実装済相当)から段階、②フルPBR移植(既存probeのcoin PBR素材参照)の二段階。
  3. **アセット**: `.mv1`→`SkinnedMesh`(FBX直読) or MV1→変換アセット。`ResourceModel::Load`でFBX(.fbx)読み分岐(`SkinnedMesh::Load`済)を優先、骨参照(`MV1GetFrameLocalWorldMatrix`)→`AnimationController`+bone-node変換。
- 変更対象: `Model.cpp`(render系)、`ComponentModel.cpp`(draw委譲)、`ResourceModel.cpp`(ロード分岐)、`Animation.cpp`(再生委譲)、`ComponentCamera.cpp`(b10既存→new: GameRender CB)、`Material`系(マテリアル→CB変換)。
- 検証: シーン単位(Title→InGame)でモデル表示/アニメ/当たり(衝突はDxLib残=従来動作)/影(段階的に劣化する旨を明記)/perf。`--dx11-game`が参考画像=正解像。
- ロールバック: `ComponentModel::Draw`分岐(`use_native_draw`, ini/define)。

#### E4-A実施結果(2026-12-09 night10) — **実装・検証PASS(静止のみ・既定OFF)**
- 実装: `System/Graphics/NativeModelRegistry.h/.cpp`新設(`--native-models`既定OFF=計画書のini/defineに対し実行時フラグ=E2/E3同様の逸脱継続)、`ComponentModel.h/.cpp`(Load末尾でfbx sibling登録+MV1参照mesh AABB fit、Drawでキュー後MV1スキップ=非アニメ限定)、`SystemMain.cpp`(Scene::Draw直後・Flush前にHDR pass 1行)。camera=`ComponentCamera::GetViewMatrix/ProjectionMatrix`(**b10供給元と同一供給=本ゲート成立**)、Device/Context=DxLib借用(§8)、OM自前state(不透明+LESS_EQUAL書込ON)でMV1キャラと深度整合。
- アセットfit実測: moon/Crystal/SmallCrystal **fit scale=1.0000**(FBX=MV1同尺寸)、z-centerオフセットはmesh単位で自動補正。Stage00.mv1/Cube.x/Ring.x=fbx sibling無し=skip(旧経路)。Player1=アニメ付き=描画はDxLib残置(登録のみ)。
- 検証(E4_EVIDENCE): 既定=従来表示完全一致(`e4_default_final.png`)、flag ON=地形/結晶native flat mesh表示+コリジョンwireframe一致・キャラテクスチャ維持(`e4_nm_final.png`)、`--native-tonemap`併用OK(`e4_nt_nm_final.png`)。**案a(衝突DxLib残置=描画と独立)実証**。シャッディング=Lambert+rimのみ(結晶の半透明/色は次段階)。
- ⚠新データ(E3凍結系列・本E4非起因): `--native-dbgdraw`単体InGame=黒(Titleは正常)、m4(tonemap+dbgdraw)InGame=黒同型、dbgdraw+native models=シーン描画・debug線欠落。詳細=CHANGELOG night10+E3_PRESENT_INVESTIGATION.md追記。

#### E4-B実施結果(2026-12-09 night10b) — **実装・検証PASS(animated native化・既定OFF)**
- 実装: `System/Graphics/NativeSkinnedRegistry.h/.cpp`新設(`--native-skinned`既定OFF)、`SkinnedMesh`拡張(`LoadAnimation`=外部アニメfbxからclip追加・mesh不要/名前照合のみ、`UseRestCorrection`=バインド正規化、未マッピングch/bone診断getter)、`ComponentModel`(`SetAnimation`で登録=Loadより後でも動く、`Update`/`PlayAnimation`でDxLibアニメ状態をミラー=**animation_がロジック駆動のまま**、`Draw`でキュー+MV1スキップ)、描画は`NativeModelRegistry::DrawPass`内(静的キュー後)。骨/チャンネルは**すべて名前照合**、未マッピングはログ+登録中止(index推測なし)。
- **キャリブレーション解決**: skinned fit空間=FBXメッシュ頂点(エクスポートZ-up)、MV1=engine Y-up → **y/z入れ替え+uniform scale 115.2493+MV1中心**で完全一致(静的path=GameRenderがノードツリー変換でMV1空間を得ていた事実と整合)。Swap*S*Tは登録時算出、非uniform時はWARNINGログ。
- 検証(E4_EVIDENCE): 5インスタンス全登録。キャラ=**直立/正サイズ/カプセル内**(`e4b_skinned_swap1`)、**3.5s後続ショットで複数キャラのポーズ変化=アニメ再生確認**(`e4b_idleB/C`)。Idle 52ch中未マッピング14=Ring/Pinky指骨=**Player1の40骨リグに元々無い骨(無害)**。
- E4-B-B素材: `GameRender::DrawMaterial`(emissive加算+baseColor.a出力のPS variant=既存Draw/CB/PS無変更)+登録時FBX material #0読込+**opacity駆動のopaque/transparentキュー分割**(transparentのみ背面→前面sort、depth test ON/write OFF、SRC_ALPHA/INV_SRC_ALPHA)。実測=Crystal/SmallCrystal **emissive=(1.498,1.498,1.498) HDR・opacity=1.000→半透明アセット無し(機構は用意済み・適用対象ゼロ)**。色味はテクスチャ由来(PBR coexist側でteal実証済み)→テクスチャ段階=E次。
- 回帰: Debug/ReleaseビルドPASS(0 error)、既定/nm/nm+sk/skのみ/nm+sk+nt/`--ui-backend=dxlib`/`--dx11-game`/`--dx11-loop`(**DX11_LIVE PASS**=frames300 exit0=設計上自動終了)/`--dx11-coexist` 全PASS(`e4c_*.png`参照)、ロングラン既定36s/全flag35s Responding、Release既定/nm+sk PASS。
- E4-C調査(報告のみ): **WoodenCrate.mv1欠損**(fbx+mtl+3texのみ=描画対象なしのアセット欠損)、`Ground.mv1/.fbx`はゲーム未参照(PoyPoy_Ground=`moon.mv1@0.005`)、`Anims/{Idle,Walk,Throw,lift}.fbx`全在(13–15MB/各=meshフルコピー埋込)、`HumanM@MagicAttackDirect2H01.fbx`=未使用、Cube.x/Ring.x/Stage00.mv1=fbx sibling無し(非登録)。
#### E4-C実施結果(2026-12-09 night10c) — **実装・検証PASS(nativeテクスチャ/マップ+クロスフェード・既定OFF)**
- 実装(テクスチャ): 新規`System/Graphics/NativeTextureCache.h/.cpp`=**既存TextureLoader(GDI+ LoadTextureRGBA)再利用**でRGBA8→共有DxLib deviceへSRV化(R8G8B8A8/1mip/linear-wrap、path cache+negative cache、`e4_textures.log`全記録)。`LoadFromMaterial`=material #0のDIFFUSE/EMISSIVEテクスチャkey→生key/fbx相対/`<fbxbase>.fbm/`順で実ファイル解決(埋込`*`=非対応ログ、**無代替**)。`GameRender`=VS uv出力+**kPsMatCodeのtexFlagsゲートt0/t1サンプリング**(null SRV非参照、CBDataMat192B、`DrawMaterial(+baseSrv,emisSrv=nullptr)`互換)。`SkinnedMesh.Vertex.uv`+`SkinnedRenderer`uv/SRV化。両registryが供給。
- **emissive合成=乗算(color×map)**: 加算ではcrystal(emissive1.498+map)が全面白飛躍→MV1(`e4c_mv1_bigcrystal`=dark navy+teal highlight)と不一致。乗算でteal発光+facet柄(MV1近似)。
- 実測key(全解決OK): mixamo残骸`'../../../../home/app/.../AlbedoWizardBody.png'`→`Player1.fbm/`、`'RPG CRYSTALS\SHARED TEXTURES\...'`→`Crystal.fbm/`(moon1263×481/wizard1024²/crystal4096²)。alpha=平均254-255=**全不透明**(半透明キュー待機)。
- クロスフェード: `SkinnedMesh::BuildPaletteBlend`=**per-joint TRS blend(pos/scale lerp+最短弧slerp)→hierarchy→palette単一セット**、`AnimationController::FadeTo`(dur0=従来動作)+`NativeSkinnedRegistry::SetClip(+blend_time)`+`ComponentModel`がゲーム`blend_time`(0.2s)をミラー(ロジック無変更)。
- 検証: `e4c_tex_nm_tone2`=結晶teal facet+発光/キャラrobe柄。`e4_native_skinned.log`=**`fade blend=0.20s`両方向記録**。回帰=Debug既定/nm+sk/all3/`--ui-backend=dxlib`+probe(dx11-game/coexist/**loop DX11_LIVE PASS 198fps**)+Release 3種+ロングラン35s×2 全緑(`e4d_*.png`)。
- 残課題(次): 結晶**発光強度がMV1より明るい**(emissive=1点調整)。blend_timeはミラー済み(変数対応済)。E3凍結不変。
#### E4-D実施結果(2026-12-10 night11) — **調査・回帰PASS(既定ON化なし)**
- emissive校正: per-material表`g_emissiveScaleByMaterial={{"Crystal_1",0.15}}`+`--native-emis-scale=<f>`追加(合成は乗算維持)。**emissive=0でも結晶ほぼ白**(実測)→原因=albedo明部facet×Lambert+rim(シェーディング段)。Tonemap=素blit/RTV=R16G16B16A16_FLOAT→>1即clamp。MV1=同一atlas使用(バイナリ内参照実査)。**露光/トーンマップ無変更**。
- アニメ回帰: 自機`idle↔walk`両方向`blend=0.20s`ログ。発見=ゲームは未登録名**"PickUp"**再生(登録は"throw"→Lift.fbx)→lift/throwクリップは**両側で未再生の既存ギャップ**(推奨:設定側で`{"PickUp",Lift.fbx}`)。スクリプト入力ではpick-up非再現→ゲームロジック変更なしでskin-probe(clips=4+**fadeTo palette blend検証**=PASS)で代替立証。
- Default ON調査: 切替可だが**①skinned instance Remove API無し(シーン往復で増)②WoodenCrate.mv1欠損(両側不可視・fbx健全)③結晶明るさ方針**が残。未登録(Cube.x/Ring.x/Stage00.mv1)はmodel毎DxLib fallback確認。
- E5調査: DxLib入力=**8関数/3ファイル+facade 7利用者**と小面。推奨=ポーリング型(GetAsyncKeyState/XInput/cursor)=imgui二重供給回避。delta=QPC由来で置換 trivial。全面playtest待ち=現夜実装なし。
- 回帰: Debug default/nm/sk/all3/dx-ui+Release 2種(`e4d2_*`)、probe=skin-probe PASS(clips=4)/game PASS/coexist 8280f安定/loop DX11_LIVE 198fps。

#### E4-E実施結果(2026-12-10 night12) — **実装・回帰PASS(既定ON化なし)**
- ①**lifetime解決**: `NativeSkinnedRegistry`にfree-list+`gen`付きpacked id(`gen<<16|(slot+1)`)+公認`Release(id)`(冪等・stale/二重=no-op)+`ActiveCount()`。全APIが`lookup(id)`経由(stale安全)。`ComponentModel`はskinned idを所有し**dtorでRelease**(unique_ptr model_でcopy不可/move未生成=単一所有者)。night11ブロッカー①解消。検証=`--scene-cycle=8`(Scene.cpp hook・既定OFF)で**20登録/20解放・slots=5有界・終端`live=0 free=5`**(16周期=40/40)。
- ②**PickUp登録**: `PoyPoy_Player.cpp` SetAnimationへ`{"PickUp","Lift.mv1",1,1.0f}`追加。`NativeSkinnedRegistry`に**anim file dedupe(`fileToClip`)**=同一fbxをalias化で**clips=4維持**。一時wiringで`fade clip='PickUp' blend=0.20s`確認→wiringは復元(PickUp状態機は現行flowでlegacy-dead)。
  - ③結晶shading方針(night11結論踏襲=要方針判断)、WoodenCrate.mv1(アセット)は引き続き残=**native静止model既定ONのブロッカー**。

#### E4-F実施結果(2026-12-11 night19) — **実装・実画面検証PASS(静的FBX-first・既定OFF)**
- **目的**: 上記§6-1)「**純FBXのみ(WoodenCrate/Halo)はnative経路にも入れない=FBX-first loader要**」および「WoodenCrateランタイム目視未再検証」を解消(静的モデルのみ)。
- 実装: `NativeModelRegistry::TryRegisterFbxOnly(model_path)`新設(`.fbx` sibling→`GameRender::LoadMesh`→`loadMatData`→**fit=IDENTITY**、MV1 handle/AABB非使用)。`ComponentModel::Load`で`.mv1不在`時に(非アニメ限定)`TryRegisterFbxOnly`を試み、`ComponentModel::Draw`のnative-meshキューを`!Initialized`ゲート**前**へ移動(MV1未ロードでもnative描画)。サイズはobject scale(`SetScaleAxisXYZ`)がworld行列で担う。gate`--native-models`既定OFF不変。
- 検証(`--native-models --scene-cycle=20`、Debug/Releaseビルド0エラー): `e4_native_models.log`=**`reg-fbxonly .../WoodenCrate.mv1 handle=3 box=(-0.400,-0.000,-0.400)-(0.400,0.800,0.400) fit=IDENTITY`**(raw 0.8m×scale10=8単位=コリジョン半径4整合)+**`mat .../WoodenCrate.fbx handle=3 name='Crate_WoodTex' texBase='Crate_wood.png'->1`**(実アセットテクスチャ、捏造無し)+**`first pass entries=16 ...1280x720`**(handle3描画提出)。目視=`.tmp/kilo/shots/e4p1_final/e4p1_dbg_cyc_14.png`(木目テクスチャ木箱を複数確認、結晶diamondと区別可)。
- 回帰: 同一runでmoon/Crystal/SmallCrystal `fitS=(1.0,...)`維持、Cube.x/Ring.x/Stage00=skip→DxLib fallback維持。**無flag起動=ALIVE+`e4_native_models.log`不出**=新規経路完全不活化。
- 限界: native pathは**material#0のみ**適用(crateは3マテリアル→brace/frame纹理は単一マテリアル制約で非適用)。`WoodenCrate_basecolor.png`不在はDxLib pathのみ(非影響)。
- **skinned FBX-firstは未実施(意図)**: skinned登録は骨空間キャリブレーションに`mv1AABB`必須、かつMV1無しのskinnedアセット不存在=検証不能。盲目実装を回避し既存skinnedはMV1経路維持。

#### E4-G実施結果(2026-12-11 night20) — **実装・実画面検証PASS(静的native PBR移植・`--native-pbr`既定OFF)**

- **目的**: §6-2「**残作業=shadingモデル強化(`--pbr-probe` specRatio 2.77が移植基準)**」を実native静的描画へ適用。既存Lambert`DrawMaterial`は比較/ロールバックのため残置。
- **実装(3ファイル)**: `GameRender.{h,cpp}`にPBR PS `m_psPbr`+`CBDataPbr`(material=(rough,metal,ambient,lightI))+`DrawPbr(...)`追加(共有`kVsCode`のworld`nrm`/`wpos`/`uv`と既存mesh VBを再利用)。`--pbr-probe`のGGX+Smith+Schlickを移植、**ただしprobe専用のfake dome normal/固定V/coin固定lightDir/Reinhard+gamma tonemapは不搬入**→実world normal+実camera eyePos、出力は**linear HDR**(`(diffuse/PI+spec)*NdotL*lightI + baseCol*ambient + emissive`、既存tonemap blitが処理、HDR RT/exposure不変)。`NativeTextureCache`=rough/metal map key/srv+scalar factor読込(本assimp 5.x=`aiTextureType_DIFFUSE_ROUGHNESS`=16/`aiTextureType_METALNESS`=15+`AI_MATKEY_ROUGHNESS_FACTOR`/`AI_MATKEY_METALLIC_FACTOR`、`aiTextureType_ROUGHNESS`は非存在)。`NativeModelRegistry`=`--native-pbr`(要`--native-models`)で`DrawPass`のopaque/transparent両列を`DrawMaterial`→`DrawPbr`切替、scalar解決=CLI>FBX factor>default、eyePos=`ComponentCamera::GetPosition()`。ノブ=`--native-pbr-rough=0.35 / -metal=0.0 / -amb=0.35 / -light=4.0`。
- **`specRatio2.77`の解読**: probe readbackの`maxLum/avgLum`(coin quad+fake dome normal+固定光+自前tonemap)=shader定数でなく"GGXが局所highlight=flatでない"の検証指標。night20でprobe再実行=`specRatio=2.774306`/`highlightOK=YES`(probe無変更・不変)。
- **Crystal**: `Crystal_1`=albedo+emissive+normalのみ、**rough/metal map無し**→dielectric scalar(rough0.35/metal0.0)fallback(log`texRough=''->0 texMetal=''->0`)。normal mapはprobe BRDF非使用=範囲外。
- **検証**: Debug/Release**0エラー**。Release実画面(無popup)でA/B目視=**`e4p2c_lambert/e4p1_lamb_7.png`(Lambert) vs `e4p2f_pbrdefault/e4p1_pbr_5.png`(PBR既定)**、いずれも茶crate/白moon/teal crystal/grey床で視認性一致。回帰=Crystal/SmallCrystal`fitS=1.0`/Player(skinned)他描画確認/`first pass entries=17 cam=1 rt=1 dsv=1 1280x720`/`error`無。**無flag=`e4_native_models.log`不出**=完全不活化。skinnedは無変更(`SkinnedRenderer`独立経路)。
- **所見(正直記録)**: probeのlightColor+Reinhard tonemapを非搬入した為、初期`amb0.15`ではcrate/moon等diffuse物体がLambert比大幅に**暗化**(旧Lambertの0.32 floorが物理的に暗い`/PI`diffuseをマスク)。light irradianceはprobe固定値でなく**正当なPBRパラメータ**として`--native-pbr-light`追加→`amb0.35/light4.0`を検証済み既定化(旧Lambert readability整合)。厳密IBL/shadow/IBL影は範囲外(未実施)。Crystalの劇的変換は未達(map無し・emissive支配・単一方向光の可視域が狭い)=**実assetのrough/metal map導入で真価発揮**。

#### E4-H実施結果(2026-12-11 night23〜26) — **静的PBR tangent-space normal map(実装・検証済・既定OFF)+前置調査(night23-25)**

- **前置調査(night23〜25、コード変更無し・証跡のみ)**:
  - night23=**CrystalクリアショットA/B**: PBR meanLum **51.7/50.4/51.0/50.2 vs Lambert 102.9/102.3/101.9/102.4(≈半分)**・彩度P .088〜.098 vs L .063〜.068。撮影手順確立=**SendInput系key注入はエンジン不達(DxLib=DirectInput読取)→`--scene-cycle=1`**、**Game.ini `GUIEditor/ShowGrid/ShowFPS=False`でgizmo隠し(撮影後復元)**、カメラ=プレイヤー追従で見掛上毎ラン漂移→同セッション相対比較(証跡`E4_EVIDENCE/night23/`)。
  - night24=**暗さ原因**: game HDR→backbuffer blit=**`ps_tonemapping.fx` passthrough(ACES/gamma comment-out、両シェーディング共通=差分無し)**。sensitivity: light×2=**+1.4のみ**/amb→0.70=**91.1≈Lambert103** ⇒ **暗さ=ambient定数項主导**。normal map=局部凹凸≠全体暗さ解決と明記(証跡`E4_EVIDENCE/night24/`)。
  - night25=**ambスイープ**: CRY meanLum 84(0.35)→141(0.80)、sat 0.465→0.443(安定)、white%=0〜0.07。**第1候補=amb0.55**(明るさLambert近似・teal保持・過明無)、第2=0.65。**既定0.35維持(候補記録のみ)**(証跡`E4_EVIDENCE/night25/`)。
- **night26 実装(4ファイル・対象=静的PBRのみ・全フラグ既定OFF不変)**:
  - `GameRender.{h,cpp}`: `LoadMesh`に**`aiProcess_CalcTangentSpace`**+頂点毎**Gram-Schmidt**直交化(assimp由来UV軸=albedoサンプリングと同一系=アライメント保証)+退化保護→**tangent/bitをVBへインターリーブ**(`GameMeshVert` 32B→56B、skinnedは独立loader=非影響)。tangent専用VS/PS変換=`kVsTbnCode`/`kPsPbrTbnCode`+`m_vsTbn`/`m_psPbrTbn`/`m_layoutTbn`(normal=t4)。`DrawPbr(...,normalSrv)`: **nullptr=従来flat-normalパスとビット同値**。
  - `NativeTextureCache.{h,cpp}`: `MaterialTextures.normalSrv`、`LoadFromMaterial`は**`aiTextureType_NORMALS`読込(本assimpでFBX"NormalMap"層=NORMALSスロット=実行ログ実証)**+`HEIGHT`fallback。
  - `NativeModelRegistry.cpp`: opaque/transparent両キューで`MatData.normalTex`供給+devトグル**`--native-pbr-nonormal`**(既定=PBRパス内使用)。
- **アセット実測**: `Crystal_1_Normal.png`=**4096×4096・24bppRGB(alpha無)**・`.fbm`のみ(`RPG CRYSTALS\SHARED TEXTURES\`→`Crystal.fbm/`解決・log`load OK`)、SmallCrystal共有。Player1`NormalWizardBody.png`もロードされるが**skinnedパス非使用=無変更**(計`texNormal->1`=3)。
- **TBN向き検証(外観推測ではない)**: デコード=**OpenGL green=Y-up**(`B=cross(N,T)`)。根拠=albedo/normal/emissiveは同一UV+同一loaderで正描画(albedoが上下反転無しで正解=assimp由来UV軸=VB/TBN軸)、assimpのtangent=T(+U)/bitangent=B(+V)由来。視覚確認=同一Crystalが**X35(flat facet鋭利)→M35(連続bump陰影)**、面跨ぎで連続=**seam/反転無し**。black hole/NaN/white clip無し。
- **回帰(Release、`E4_EVIDENCE/night26/logs/`)**: R1 default(無ログ=inert)・R2 nm・R3 nm+pbr・R4 nm+pbr+nonormal・R5 nm+pbr+sk+fx・R6 全flag(input=native/timer)+sc20=**全Responding生存**。scene-cycle路=R3b/R4b`first pass`+`texNormal=3`+err0、R6終端**`live=0 slots=5 free=5`**。R6**60s WS=629/624/625MB平坦=リーク無**。ビルドDebug/Release 0エラー(警告3=既存`RenderProbe`)。Game.ini(gizmo隠し)=復元git diff clean(*初期復元をASCII再エンコード→SJISコメント文字化け→`git checkout`修復。以後ini編集はバイト-safe*)。
- **制約(今回遵守)**: commit/push/branch無し・二重device/swapchain無し・E3凍結維持・ゲームロジック/衝突/アニメ/アセット変更無し・全native既定OFF維持・新E番号なし(E4系列内)。証跡=`E4_EVIDENCE/night26/`。
- **残課題**: ①per-region数値統計の採番失敗(PS LockBitsバグ)=次夜スクリプト修正で補足可(視覚+ログで十分だが記録として)②amb0.55の既定化/`--native-pbr-nonormal`撤去方針=要ユーザー③Crystal rough/metal map(真の劇的改善)=アセット導入要。

#### E5-A実施結果(2026-12-10 night12) — **native入力実装・回帰PASS(既定はDxLib維持)**
- `System/Input/InputBackend.h`=`UseNativeInput()`(`--input-backend=native`、既定=DxLib)。facade署名不変=**二系統分岐(ロールバック可)**。
- `InputKey`=`FillKeysNative`: **`KEY_INPUT_*`はDirectInput DIKスキャンコード(DxLib.h:SPACE=0x39/W=0x11/UP=0xC8)でVKではない**ことが根因(素`GetAsyncKeyState(vk)`fillはgameの読むindexと不一致)。`dik_to_vk()`表(grep判明の**使用24コードのみ**、未使用=0安全)でVK変換→解決。
- `InputMouse`=Win32 cursor/`GetAsyncKeyState(VK_L/R/MBUTTON)`branch。`InputPad`=XInput→`DINPUT_JOYSTATE` shim(**DxLib `XINPUT_STATE`衝突回避に`#define XINPUT_STATE KiloXInputState`ラップ必要**)。
- **imgui入力arch判明**: imguiは`SystemMain.cpp:368`で**DxLib mouse直呼び(無条件)**→`--input-backend`は**Input:: facade消費者のみ**作用(カメラルック`ComponentCameraController.cpp:44-49`/editor pick`Scene.cpp:1190`)。**二重供給なし**(nativeはfacade bufferのみ書込、imgui/DxLibは不変)。
- 検証: native keyboard=title `SPACE`→InGame・`W`→`fade inst=1 clip='walk' blend=0.20s`=**dxlib既定と等価**。mouse smoke=無crash/Responding=True。30s nativeロングラン=**全check Responding=True+walk fade12回**。Debug/Release×6構成+probe(loop DX11_LIVE frames300/coexist frame600 Responding/skin fade=1)全緑。**残=詳細mouse-look/pad実機(ハード無)、全面playtest(実機協力要)**。

#### E5-B前: DxLib API全体棚卸し(2026-12-10 night13 Phase1 — 実測154種)
調査法=`dxlib/DxLib.h`の`extern`宣言2424種に対し`src`(非Sample)を`rg -wF`し使用突合=**154種**。頻度表=`E5_EVIDENCE/dxlib_api_usage_game.txt`。カテゴリ別(Native代替/影響/優先度):
| # | 分類 | 代表API(頻度) | Native代替 | 既存影響 | 難易度 | 優先度 |
|---|---|---|---|---|---|---|
| 1 | 描画/UI文字 | DrawFormatString/DrawString/SetFontSize(9)/DrawRoundRect(5)/DrawCircle/Oval/Line/GetDrawStringWidth/DrawExtendGraph | E1=imgui bg draw list(既定IMGUI)済 | 残=debug overlay+`--ui-backend=dxlib`比較路のみ | 低 | 低(比較路維持) |
| 2 | 入力 | GetHitKeyStateAll(2)/GetJoypadNum(2)/GetJoypadDirectInputState/GetMousePoint(3)/GetMouseInput(2)/SetMousePoint(2)/SetMouseDispFlag/CheckHitKey(mainループESC) | **E5-A=native実装済**(`--input-backend=native`)。今回検証:keyboard等価/mouse client座標一致(log)/pad=実機要 | 既定dxlib維持 | 低(済) | **DONE** |
| 3 | 時間管理 | GetNowSysPerformanceCount/ConvSysPerformanceCountToMicroSeconds/GetNowCount(2=srand seed) | **E5-B=native QPC実装済**(`--native-timer`)。GetNowCount(seed)は保留 | delta/HUDタイマ/blend/物理に波及(等価検証済) | 低 | **DONE(seed除く)** |
| 4 | モデル/アニメ | MV1LoadModel/Delete/Duplicate・MV1GetFrameLocalWorldMatrix(9)/GetFrameNum(5)/SearchFrame・MV1AttachAnim/SetAttachAnimTime/SetAttachAnimBlendRate・MV1SetUseOrigShader(3)/MV1DrawFrame/DrawModel/MV1GetMesh* | E4=native描画済(`--native-models`/`--native-skinned`)。**衝突系(MV1CollCheck_Line(7)/Capsule(6)/CollResultPolyDimTerminate(6)/ReferenceMesh系/SetWireFrame)**=意図的にDxLib残置(案a) | 衝突=ゲームロジック本体(変更不要) | 中(ゲート) | ゲート(衝突Jolt/WoodenCrate) |
| 5 | テクスチャ | LoadGraph(2)/DeleteGraph/GetGraphSize/SetUseTextureToShader(11)/GetColorU8(4) | E4-C=NativeTextureCache共有device SRV済 | MV1描画側はDxLibテクスチャ路残置 | 中 | モデル路(E4/E7)連動 |
| 6 | サウンド | **無(0種)** | 不要 | ゲームは音無 | - | 対象外 |
| 7 | エフェクト | 無(EffekseerStub全stub/ParticleManager native) | Particle native済 | なし | - | 対象外 |
| 8 | ウィンドウ/画面 | DxLib_Init(2)/DxLib_End(4)/ScreenFlip(2)/ProcessMessage/IsProcEnd/SetGraphMode/SetZBufferBitDepth/SetAlwaysRunFlag/SetDrawScreen/clsDx(1)/GetMainWindowHandle | 無し(E6=hwnd自前化+自前present=二重SwapChain禁止規則に抵触) | 現行正常・E6までDxLib device供給者として必須 | 高(最終) | **E6(最後)** |
| 9 | ファイル/async load | SetUseASyncLoadFlag(6)/SetASyncLoadFinishCallback(3)/WaitHandleASyncLoadAll/FileRead_fullyLoad_* | MV1/graph asyncに紐づく | 単独で外せない | 中 | モデル/アセット路連動 |
| 10 | その他 | ①色定数 GetColor(87)/GetColor2/GetColorU8 ②DxLib 2D/3D描画状態 SetUseLighting(22)/SetLightEnable(16)/SetUseZBuffer3D(5)/SetUsePixelShader/VertexShader/GeometryShader/DrawMode/TextureAddressMode/DrawAddColor ③CB経由 Create/Delete/Get/Buffer/Set/UpdateShaderConstantBuffer(b4/b10/b11計17) ④数学 MMult/MScale/MGetIdent/GetMatrixZXYRotation/CreateRotationZXYMatrix/VRad ⑤衝突幾何 Segment/HitCheck_* ⑥ConvScreenPosToWorldPos(picking) ⑦printfDx(13,debugのみ) ⑧カメラ SetCameraViewMatrix/GetCameraViewMatrix/SetupCamera_*(3,FF互換のみ) | ①inline化可(87所=大churn)②E7描画路確定後掃除③plan「軽量既知作業」だがMV1描画と交錯=限定的影響ではない④DirectXMath可(低頻度)⑤衝突ゲート⑥picking native化要⑦debugのみ⑧**ゲーム3D実描画はDxLibカメラ不使用(b10 native供給済=E0新事実1)** | ①無②無(可視のみ)③有(描画)④無⑤ゲームロジック⑥editor | 低〜中 | 低(E7掃除/軽量CBは専用タスク) |
- **恒久維持(削除しない)**: `RenderVertex(12)`=native描画前DxLib保留flush=§8共存生命線。`RefreshDxLibDirect3DSetting()`=imgui後復元。これらは「削減対象」でなく「ブリッジ」。
- **本E5-Bで削減したDxLib API**: 時間管理=`GetNowSysPerformanceCount`+`ConvSysPerformanceCountToMicroSeconds`(1箇所/SystemMain.cpp、`--native-timer`時native)。Sound/Effect=元々0。入力facade=E5-A済(既定は比較用残置)。

#### E5-B実施結果(2026-12-10 night13) — 実装・回帰PASS(delta-time native化・既定はDxLib維持)
- 実装: `SystemMain.cpp`に`NativePerfMicroSec()`(QueryPerformanceCounter+周波数、`(c/f)*1e6+(c%f)*1e6/f`で64bitオーバーフロー回避)+`UseNativeTimer()`(`--native-timer`既定OFF)。`GetPerformanceCounterMicroSec()`を分岐=既定はDxLib `GetNowSysPerformanceCount`路のまま比較可能(二重実装ではなくA/B切替)。
- 数値等価(一時delta-log probe→証跡`E5_EVIDENCE/e5_timer_{dx,qpc}.log`): dx mean=15.401ms(min14.485) / qpc mean=15.361ms(min14.340)、frame1起動ヒッチ両側~85-92ms一致。
- 挙動等価: `--native-models --native-skinned --native-tonemap --input-backend=native --native-timer`でwalk再生+**blend=0.20s(=delta由来)厳守**(`e5b_nattimer_*.png`)。
- 回帰: Debug/ReleaseビルドPASS(0 error)。今回実行=Debug×{default/all3/native/nattimer/native+timer/uidx}+Release×{default/native+timer}=**全Responding**(`e5b_p6_*.png`)。probe=skin fade=1/loop DX11_LIVE frames300 fps199/coexist frame480 Responding。**lifetime(scene-cycle native-timer時)=登録/解放均衡(終端live=0 free=5)**(汚染ログ45/5は再実行で10/10に訂正=リーク無し)。30s native-timer+native-inputロングラン=全check Responding。
- 保留/次: `GetNowCount`(WinMain srand seed)はE6隣接・挙動中立で保留。残るE5後続=**E6=ウィンドウ/flip/ProcessMessage/async-load(DxLib_Init/device供給者)**へ依存、単独安全領域は尽きた(下記)。

### E5: 入力native化(C類)
- 変更: `InputKey.cpp`(`GetHitKeyStateAll`→`GetAsyncKeyState` or WM_KEYDOWNフック+raw state)、`InputPad.cpp`(XInput)、`InputMouse.cpp`(WM_MOUSEMOVE/`GetCursorPos`)、`KEY_INPUT_*`→エンジン独自enum(呼出多数→`InputKey.h`で互換alias)、delta_time: `SystemMain.cpp:72`(QPC化)。
- リスク: 中(入力体験/焦点/フルスクリーン)。imgui win32 backendは既にhwnd入力を得ている(重複供給に注意)。
- 検証: キー/パッド/マウス/ImGui入力/`SceneInputKey/Pad`サンプルシーン/playtest全面。
- ロールバック: 旧DxLib入力を二系統維持(分岐)。

### E6: ScreenFlip/ウィンドウ(DxLib依存の最後)
> **night15方針決定: 案A採用により当面の移行対象外**。HWND/SwapChain/Present自前化は保留(E6-A=棚卸し完了/E6-B=本窓接続せず保留/E6-C〜G=実施しない)。下記は将来案C選択時の参考設計として残置。
- 前提: E0-E5完了+衝突Jolt解決+**hwnd移行**(DxLib所有→自前。ImGui::hwnd/SetHookWinProc/`Scene.cpp:814 DestroyWindow`系)。
- 変更: `WinMain.cpp` — `RendererDX11::Init(自前hwnd)`+present、`ProcessMessage`/`ScreenFlip`/`DxLib_Init`/async load機構(`WaitHandleASyncLoadAll`)の除去、`DxLib_End`対応。
- ここに至るまで`DxLib_Init`は**device供給者**として維持する(=二重device不許可)。
- ロールバック: `--no-dxlib` flag相当。

#### E6事前調査・設計(2026-12-10 night14) — **調査のみ(実装なし)**
##### Phase0 現状(実コード確認・ファイル/関数/行)
- **HWND生成/所有者**: 生成は`DxLib_Init()`(WinMain.cpp:209)のみ。全表示設定はinit前DxLib呼出=`SetProcessDpiAwarenessContext(PER_MONITOR_AWARE_V2)`(146)→`SetUseCharCodeFormat`(160)→`SetUseDirect3D11AdapterIndex`(163)→`SetGraphMode(168)`→`ChangeWindowMode(!fullscreen)`(181)→`SetWindowSize`(186)→`SetUseBorderlessWindowFlag`(205-207)→`SetUseDirect3DVersion(DX_DIRECT3D_11)`(194)→`SetZBufferBitDepth(32)`(197)→`SetASyncLoadThreadNum(4)`(200)→`DxLib_Init`。**取得**=`DxLib::GetMainWindowHandle()`: ImGui.cpp:217(imgui win32)/InputMouse.cpp:57(native mouse)/Scene.cpp:769/808(MessageBox)/**818(DestroyWindow)**/SystemMain.cpp:235-237(GetDC/ReleaseDC)/Shader.cpp:112(MessageBox)/ComponentTransform.cpp:33-34(GetWindowRect/GetClientRect)。
- **DxLib_Init/End位置**: Init=WinMain:209(表示設定後・Effekseer/自前sys初期化前)。End=WinMain:332(全自前sys終了後=最後)。失敗時: 235(Effekseer失敗→DxLib_End)。
- **Device/Context/SwapChain所有者**: 全て**DxLib所有**。借用=`GetUseDirect3D11Device/DeviceContext/BackBufferTexture2D/DepthStencilTexture2D`(Render.cpp:27-28/56/64, Texture.cpp:120/155, ImGui.cpp:70-71, DebugDraw3D.cpp:120-121, Tonemap.cpp:63-64, DxCoexistLayer.cpp:197-199, PoyPoy_UI.cpp:74, NativeModelRegistry, Model.cpp:50/189/344/373)。**native層はdevice/swapchain非所有**。`RendererDX11`(RendererDX11.cpp:17-74=自前`D3D11CreateDevice`+factory+`CreateSwapChain`B8G8R8A8 DISCARD+自前RTV/D32-DSV+`Present(1,0)`)は**probe専用**(`--dx11-*`)、自前HWND・DxLibと同一ウィンドウで共存した実績ゼロ。
- **BackBuffer/RTV/DSV寿命**: `RenderInit()`(WinMain:257=Init後)がDxLib bb/DSテクスチャを`shared_ptr<Texture>`でラップ(Render.cpp:30-31)。`Texture`は`initialize()`(Texture.cpp:134-195)で`d3d_resource_`(ComPtr=**AddRef**)に保持し**自前RTV/DSV/SRVのみCreate**。`clear()`(18-29)はview+resourceの`Reset()`(参照解除)のみで**DxLibテクスチャは解放しない**。`GetBackBuffer()/GetDepthStencil()`(Render.cpp:232/240)。破棄順序: `RenderExit()`(WinMain:328)→`DxLib_End()`(332)で正(借用→先にview解除→後device消滅)。
- **HDR→Present関係**: `SystemDraw()`(SystemMain.cpp:526)=HDR native(R16G16B16A16・SystemInit生成)をRT指定(531)→`Scene::Draw()`(MV1)/`NativeModelRegistry::DrawPass`(562)/`DebugDraw3D::Flush`(569)が**全部HDRへ**→`SetRenderTarget(GetBackBuffer(),GetDepthStencil())`(576)→**トーンマップ=HDR→DxLib backbuffer書き込み**(579 `Tonemap::Blit` or 580 `CopyToRenderTarget`→DxLib `DrawPrimitive2DToShader`)。**Present対象=DxLib swapchainのbackbuffer**。`ScreenFlip()`(WinMain:315=DxLib present)。native層はゲームフローで一度もPresentしない。
- **ループ/終了順序**: while(`ProcessMessage()==0 && CheckHitKey(ESC)==0 && !IsProcEnd()`)→Begin→RT設定+Clear+clsDx→Input*Update→ImGuiUpdate→GameUpdate/SystemUpdate/Effekseer→GameDraw/SystemDraw/DrawEffekseer3D/ImGuiDraw→End→**ScreenFlip**。終了: DxCoexistLayer::Shutdown→ImGuiExit→Input*Exit→GameExit→SystemExit→RenderExit→Effkseer_End→`WaitHandleASyncLoadAll`→DxLib_End。
- **リサイズ/DPI/フルスクリーン**: **起動時に一度のみ**固定(WINDOW_W/H=ini 165-166, SetWindowSize 186, fullscreen=ini/MessageBox 170-181)。**ランタイムWM_SIZE対応・backbuffer再生成・ランタイムfullscreen切替なし**(事実)。DPI=起動時per-monitoraware+imgui DpiEnableScale*。device reset=Effekseer callback登録(240-241)頼み。native層は固定サイズ初期化、resize/device-loss非対応。
- **DxLib/Native描画順序・復元(§8生命線)**: native描画前に`RenderVertex()`(DxLib保留flush、Render.cpp:158+DxCoexistLayer:329)→自前OM state→draw→native後`RefreshDxLibDirect3DSetting()`(ImGui.cpp:288, DebugDraw3D:316, Tonemap:170, NativeModelRegistry:430, DxCoexistLayer:359)。imgui毎フレーム成功=共存実績。
- **ImGui接続**: `ImGui_ImplWin32_Init(GetMainWindowHandle())`(217=**DxLib HWND**)+`ImGui_ImplDX11_Init(GetUseDirect3D11Device/Context)`(72=**DxLib device**)+`SetHookWinProc`(199-212=WM_CLOSE→`process_end`+`SetUseHookWinProcReturnValue(TRUE)`, default→ImGui_ImplWin32_WndProcHandler)。`IsProcEnd()`=process_end(98)。ViewportsEnableでimguiが自前ポップアップ窓管理。

##### Phase1 E6依存単位表
| 単位 | 現状/DxLib依存 | 使用箇所 | Native代替 | 依存(先行) | 難易度 | 影響 | 回帰リスク | 切替 |
|---|---|---|---|---|---|---|---|---|
| Window生成/破棄 | DxLib_Initが生成、DxLib_Endが破棄 | WinMain:209/332, Scene.cpp:818 DestroyWindow | `CreateWindowEx`+`DestroyWindow`(RenderProbe実績) | 下記SwapChain同時移行 | 中 | 全 | 起動失敗/終了リーク | 起動手順分岐 |
| HWND管理 | DxLib所有、`GetMainWindowHandle()`参照のみ7箇所 | 上記Phase0 | 自前HWND保持+関数切替 | Window生成 | 低 | imgui入力/native mouse/rect取得/ダイアログ | 参照切替漏れ | 関数差し替え |
| メッセージループ | `ProcessMessage()`(DxLib) | WinMain:274 | `GetMessage`+`TranslateMessage`+`DispatchMessage` | Window生成 | 低 | 入力/終了 | ループ停止 | ループ分岐 |
| フォーカス/アクティブ | DxLib内部+hook+imgui | ImGui.cpp:199 hook | WM_ACTIVATE/WM_SETFOCUSを自前wndproc | HWND管理 | 低 | 入力停止 | 入力暴走 | wndproc |
| クライアント領域/サイズ | `GetWindowClientRect`(218)/`GetClientRect`(CT:34) | WinMain/CT | `GetClientRect`(Win32) | — | 低 | UI配置/viewport | 位置ずれ | 関数切替 |
| リサイズ/DPI | **未対応(固定)** | なし | WM_SIZE/WM_DPICHANGED→bb再生成 | SwapChain/RTV | 高 | 描画解像度 | 画面破損 | 現状不変(非対応維持) |
| フルスクリーン | 起動時ChangeWindowModeのみ | WinMain:181 | DXGI fullscreen flag切替 | SwapChain | 高 | 表示 | モード破損 | 現状不変(非対応維持) |
| SwapChain | DxLib所有(1個) | 内部(RenderVertex/ScreenFlip) | `IDXGIFactory::CreateSwapChain`(RendererDX11.cpp:52実績) | Window生成 | 中 | Present | **二重SwapChain=禁止** | — |
| Present | `ScreenFlip()` | WinMain:315 | `swap->Present(1,0)`(RendererDX11.cpp:100実績) | SwapChain | 中 | 画面更新 | ティア/フリーズ | flag |
| BB/RTV/DSV | DxLib bb/DSをTextureラップ(借用) | Render.cpp:27-31/232-240 | 自前swap->GetBuffer→RTV+自前D32(RendererDX11:55-67実績) | SwapChain | 中 | 全描画 | 解放順序 | — |
| device-loss復旧 | Effekseer callback+DxLib internal | WinMain:240-241 | DXGI resize/Present(DXGI_ERROR_*)検出 | リサイズ | 高 | 安定性 | フリーズ | 現状不変 |
| ImGui接続 | DxLib HWND+hook+device | ImGui.cpp:199/217/72 | 自前HWNDにwndproc直結(自前Init)+自前device | HWND/device | 低 | UI入力 | UI反応せず | flag |
| DxLib共存/終了 | RenderVertex/Refresh順序+DxLib_End最後 | 多数(§8) | DxLib撤去時は不要 | 全DxLib描画撤去 | 高 | 全 | 順序競合 | — |

##### Phase2 Present経路3案比較
- **案A(DxLib Window/SwapChain/Present維持, native描画継続)= 現行そのもの**。安定・既存回帰済。DxLib依存は「device供給者+present」に局所化。実装コスト0。**DxLib present依存は残る**。リスク: 低。
- **案B(HWND自前, SwapChainはDxLib共有)= 実装不能(公認API無し)**。DxLibは`DxLib_Init()`内で自前ウィンドウ+swapchainを生成し、**外部生成HWNDへ付与する公開機構が存在しない**(調査で確認・未確認事項はPASS化しない)。DxLibが掴んでいるHWNDを差し替えるとimgui/mouse/ダイアログ/`DestroyWindow`/DxLib内部present全てが壊れる。**→ 案Bは成立しない**。現実に成立する次の段階は案C。
- **案C(Window/SwapChain/Present自前)= 真の最終形だが big-bang**。成立条件: **同一HWND上はSwapChainは1個のみ**(DxLibのbbがPresent対象)。共有device共存(E0)は「全描画をDxLib単一swapchain→ScreenFlip経由」で流れるから成立している。**native Presentを入れるにはDxLibのswapchain生成を止める=事実上DxLibのgraph/window役割撤去**。MV1描画+`MV1CollCheck`(碰撞)は`MV1LoadModel`ハンドル→DxLib device/モデル系を要する(案aで残置中)ため、**DxLib_Initを落とせず、SwapChainも落とせない**。よって案Cは以下を前提に要求: ①碰撞Jolt化(MV1ハンドル撤去=現未解決)②full native render parity(MV1静的/アニメ/WoodenCrate資産/shading)③E3トーンマップ黒問題の解、またはHDR→自前swapchainへnative blit+Present(E3黒問題はbackbuffer書き込み起因なので**自前swapchainなら影響外**の可能性があるが未検証)。
- **重要発見(事実)**: E0共有device共存は成功しているが、それはDxLib swapchainを共有しているから。**device共有は可能でもswapchain/present共有は設計上不可(1HWND=1SwapChain)**。従って**present自前化は段階導入できず、DxLib描画の全撤去と同時**にしか成立しない。二重swapchainは禁规则通り不可。

##### Phase3 推奨構成(現行E0共存を壊さない)
- **現段階の推奨=案A定着**。native描画基盤(E0〜E5)は維持し、**DxLibは「device供給者+swapchain/present」の最小限に局所化**した状態を一つの正当な着地点とみなす(独自エンジン=描画/入力/時間はnative、ウィンドウ/presentはDxLib託送)。このままでもDxLib依存は§3表の通りウィンドウ/present/device供給に集約済み。
- **最終(案C)の所有権設計(実装は前提充足後)**: Window/HWND=自前(CreateWindowEx)/Device+Context=自前D3D11CreateDevice(SwapChain要のためDxLib借用不可)/SwapChain=自前IDXGIFactory/Present=自前swap->Present/BB-RTV-DSV=自前swap管理/ImGui=自前HWND+自前device直結/SetHookWinProc廃止し自前wndprocで`ImGui_ImplWin32_WndProcHandler`呼出。**DxLib撤去可能条件**=上記①碰撞②full render parity③async-load native化(`WaitHandleASyncLoadAll`撤去)④2D残(DrawFormatString等)=imgui化完了。**共存期間はDxLib device借用のまま(案A)で、案Cへは全撤去一気**。
##### Phase4 E6工程分割案(安全度順)
| 工程 | 内容 | 前提 | 変更予定 | 完了条件 | 回帰 | ロールバック | 他影響 |
|---|---|---|---|---|---|---|---|
| **E6-A** | Window/HWND/DxLib表示API完全棚卸し(**今回完了**) | なし | 0(調査のみ) | 上表+全呼出点網羅 | — | — | なし |
| **E6-B** | Win32窓単独生成/破棄+native Presentの**単独検証(非ゲーム)** | なし | RenderProbe(既にある)拡張のみ | `--e6-window-probe`で自前窓+swap+Present+リサイズ応答 | probeログ+png | probe削除 | ゲーム無関係 |
| **E6-C** | **共存の限界検証**: 同一HWND二重swapは不可と確認済→代替(別窓native描画+ゲーム窓DxLib or DxLib offscreen→native blit)の妥当性調査 | E6-B | 0(設計追記のみ可) | 二重swap不可の再確認+代替案の可否判定 | — | — | なし |
| **E6-D** | リサイズ/DPI/フォーカス対応(自前窓前提) | E6-C結論 | WinMain/wndproc | WM_SIZE/WM_DPICHANGED→RT/viewport再生成 | 全+リサイズ手動 | 旧固定 | 描画解像度 |
| **E6-E** | native SwapChain/Present単独検証(ゲーム窓で) | **碰撞Jolt+render parity** | WinMain/RendererDX11統合 | 自前swap→Presentでゲーム表示 | 全 | `--no-dxlib`撤去 | 全 |
| **E6-F** | HDR→自前swapchain接続(トーンマップ最終) | E3 or自前blit/E6-E | SystemMain/Tonemap | HDR native blit→自前bb→present(E3黒問題回避確認) | 全+色比較 | 旧blit | 画面 |
| **E6-G** | DxLib device/描画撤去+最終回帰 | ①碰撞②render parity③async④2Dimgui | WinMain/全描画 | `DxLib_Init/End/ScreenFlip`撤去・依存0 | 全+長時間+Release | 全 flag | 全 |
- **現段階で安全に着手可能=E6-A(完了)+E6-B(probeのみ)**。E6-D〜Gは**碰撞Jolt/E3/render parity/async/2Dが前提**で、これらは現存ブロッカー(§9/night13所見)に直結→ユーザー判断無くして着手不可。E6-Cは実装でなく設計再確認。
##### Phase5 既存機能への影響(凍結維持・再調査しない)
- `--dx11-game/loop/model-loop`/`--dx11-coexist`: 案A定着なら**無変更無影響**。案Cは全撤去後に再検証必至(RendererDX11と統合)。
- `--native-models/-skinned/-input/-timer`: 案Aで無変更。案Cでdevice借用→自前device置換時、各Init(device,ctx)呼び出し先のみ変更(設計はdevice引数注入済=影響局所)。
- ImGui: 案A無影響。案C=HWND/device/wndproc差替のみ(設計上容易)。`--ui-backend=dxlib`比較路=案Cで撤去対象(DxLib 2D描画残存)。
- HDR/シーン遷移/アニメ/入力/衝突: 案A無影響。衝突は案C前提=Jolt(未解決)。E3既知問題(`--native-tonemap`+`--native-dbgdraw`/`--native-dbgdraw`単体黒)は**凍結維持・本調査対象外**。

### 方針決定(2026-12-10 night15)：案A正式採用／DxLib共存構成を維持(調査のみ・実装なし)
- **採用=案A**。Window生成/破棄・HWND管理・メッセージループ・Device/Context/SwapChain・BackBuffer・Present(`ScreenFlip`)・既存互換=**DxLib託送を維持**。DxLib完全撤去は当面の目標としない。現E0共存構造を維持。
- **E6の扱い**：E6-A=**完了**。E6-B=**本番窓接続せず保留**。E6-C〜G=**現時点で実施しない**。HWND/SwapChain/Present自前化は**保留**。E6は「未完了のまま放置」ではなく**案A採用により当面の移行対象外になった**と明記。
- **native化を継続する対象**：FBX読込(Assimp)/静的モデル描画/skinning・bone/アニメ・cross-fade/テクスチャ管理/materia・shader/emissive/パーティクル・エフェクト描画/必要2D。**DxLib描画を残す場合は理由+使用箇所を下記に明示**。
- **厳守**：E3凍結問題の再調査なし／既存衝突判定の変更なし／Effekseerの削除・置換なし／モデル・エフェクトの代替アセット自作なし／git commit/push/branchなし／未確認事項を完了扱いにしない。

#### night15 残存native化の棚卸し(実測・file:line)
##### 1) MV1依存の残存(3層、削除しない=案A)
- **衝突(意図的残置)**：`ComponentCollision.cpp` `MV1CollCheck_Line`(7)・`Capsule`(6)・`CollResultPolyDimTerminate`、`Scene.cpp:1644` raycast、`ComponentCollisionBox.cpp:22/39/79`(`data/System/Cube.x` debug box描画)。案Aで維持・変更不要。
- **モデル生成基盤(native描画もここを経由)**：`Model.cpp`(`MV1GetTriangleList*`/`MV1Get*Material`/`MV1GetTriangleListVertexType`等)が**MV1 handle**を基に頂点/マテリアル構築。`NativeModelRegistry/NativeSkinnedRegistry::TryRegister(path_,*model_)`(ComponentModel.cpp:100/562)も**MV1読込成功後にAABB/fit元としてMV1を消費**→**純FBXのみ(WoodenCrate/Halo)はnative経路にも入れない**。純FBX対応=FBX-first loader新設(専用タスク)が必要。
- **アニメ論理**：`Animation.cpp:517/533` `MV1LoadModel`(.mv1 anim)。**DxLib `animation_`がロジック源(night10b方針)**、native clipは.fbxsibling。`ComponentModel`ノードAPI(`MV1GetFrameNum/Name/LocalMatrix/LocalWorldMatrix/SearchFrame`)多数=エディタgizmo依存。

##### 2) モデル別現況(ゲーム非Sample)
| モデル | ゲーム参照 | fbx | 形態 | native既成 | 現既定 | 残作業 |
|---|---|---|---|---|---|---|
| Player1(NPC/Dummy) | `PoyPoy_Player.cpp:49`+`PoyPoy_NPC.cpp:26`+`PoyPoy_Dummy.cpp:25`(Player1.mv1, anim Idle/Walk/**Lift**.mv1=lift.mv1実在/case-insensitive) | 有 | skinned | `--native-skinned` | DxLib | native既定化は②を除き候補/全面playtest要 |
| moon(Ground) | `PoyPoy_Ground.cpp:19` Terrain/moon.mv1(×0.005) | 有 | static | `--native-models` | DxLib | native既定化候補 |
| Crystal | `PoyPoy_Crystal.cpp:14`+`PoyPoy_BuffItem.cpp:32`+`PoyPoy_Throwable.h:151` Crystal.mv1 | 有 | static | native(static) | DxLib | **shading品質(3項)** |
| SmallCrystal | `PoyPoy_SmallCrystal.cpp:14` Object/SmallCrystal.mv1 | 有 | static | native(static) | DxLib | 同上 |
| **WoodenCrate** | `PoyPoy_Crate.cpp:25` Items/WoodenCrate.mv1 | **fbx/mtl/blendのみ・.mv1不在** | static | **static native可(FBX-first loader=night19実装済・`TryRegisterFbxOnly` fit=IDENTITY)** | **native描画済(目視)**(既定は依然`--native-models`OFF) | **対応済(night19)** |
| Ring.x | `PoyPoy_Spawner.cpp:23` Primitive/Ring.x | なし | static primitive | 不可 | DxLib | 残置 or imgui化 |
| HaloOuter/Inner | **ゲーム参照なし**(probe/AssimpProbeのみ) | 有+Halo_star/gold.png | static? | n/a | 未統合 | 用途確認・統合設計(次) |
- **WoodenCrate実測**：`data/Game/Models/Items/`にWoodenCrate.fbx/.mtl/wooden_crate.blend+`Crate_wood/frame/brace.png`はあるが**WoodenCrate.mv1が無い**。`PoyPoy_Crate.cpp:45`の`SetDiffuse("...WoodenCrate_basecolor.png")`も**png実体なし**。→`ComponentModel::Load`(:80)`CheckFileExistence`がfalse→`ErrorFileNotFound`→model未読込→**native登録も不発→描画スキップ**=木箱が現状描画されない(ランタイム目視は今回未再検証)。対応=mv1用意 or FBX-first loader(代替アセットは自作しない)。
  - **→ night19対応済**: `NativeModelRegistry::TryRegisterFbxOnly`で**静的FBX-first loader実装**。`--native-models`時、MV1不在でも`.fbx` siblingをfit=IDENTITYで登録(object scaleがサイズ担当)し描画。実画面(`e4p1_dbg_cyc_14.png`)で木目テクスチャ木箱の描画を**目視確認**。native pathはFBX内material#0(`Crate_WoodTex`→`Crate_wood.png`)を使用するため上記`basecolor.png`不在は非影響。詳細=本節E4-F。

##### 3) Crystal/shading品質(残作業)
- MV1 ground truth med=(86,124,147)(`e4c_mv1_bigcrystal.png`)。白facetの主因=albedo明部×Lambert(0.32+0.60d)+rim(**emissiveでない**、night11確定)。native=簡易Lambertのみ→roughness/metal/specular/PBR未モデル。
- **残作業=shadingモデル強化**→**対応済(night20・E4-G)**: GGX BRDFを`GameRender::DrawPbr`へ移植(`--native-pbr`既定OFF、`--pbr-probe` specRatio2.77の検証済みBRDF再利用、Lambertは比較/ロールバック残置)。実assetのrough/metal map導入でCrystalの劇的改善が見える(現状dielectric scalar)。`--native-emis-scale`は既設ノブ(小校正用)。→**night26・E4-Hで静的PBRへtangent-space normal map適用(詳細/凹凸、既定OFF、証跡`E4_EVIDENCE/night26/`)**。暗さ原因はnight24でambient定数項主導と確定、amb=0.55候補はnight25で記録(**既定0.35維持・要ユーザー判断**)。

##### 4) Effekseer現状(調査のみ・削除/再接続しない)
- **Stage1で実Effekseerライブラリは既に撤去済み**：`Precompile.h:61-69`が`EffekseerForDXLib.h`の依存を外し`System/Utils/EffekseerStub.h`をinclude。
- **stub範囲**(`EffekseerStub.cpp`): `Effekseer_Init`/`Effkseer_End`/`SetGraphicsDeviceLostCallback`/`Sync3DSetting`=**no-op**。`Update/DrawEffekseer3D`→`DxCoexistLayer::Update/Draw`。`Load/Play/Stop/Delete/SetPos/SetScale/SetRotation/SetSpeed/IsPlaying`→**`ParticleManager`**(native DX11 billboard)。ゲーム呼出=`ComponentEffect.cpp`(Load:94/Play:342/Set*/Stop:327)+`PoyPoy_Bomb.cpp:117`(hanabi.efkefc)+`PoyPoy_Crate.cpp:103`(hanabi)+`ComponentKnockback.h:102`(hit.efkefc)。
- **資産の有無**：`data/Game/Models/Effect/`=hanabi.efkefc/hit.efkefc/test.efkefc + .efkソース + hit.efkpkg + `resources/{core,star,ring}.png`+`Image/Circle.png`が**実在**。
- **.efkの扱い(事実)**：`ParticleManager::Load`(ParticleManager.cpp:45-61)は**`.efk/.efkefc`を一切パースせず、パス文字列をlowercaseしてキーワード(water/ice/heal/buff/smoke/dust、else=warm-fire既定)でハードコード`ParticleConfig` presetを選ぶだけ**→実際のエフェクト定義(パーティクル数/スプライト/色カーブ等)は無視。テクスチャcore/star/ring.pngも未使用。
- **有効化の穴(最重要)**：`ParticleManager::Enable`の呼出箇所は**`DxCoexistLayer::Init`(DxCoexistLayer.cpp:289=`--dx11-coexist`層)とprobe(RenderProbe.cpp:1010/2394)のみ**。**既定ゲームフロー(WinMain/SystemInit)はEnableしない**→`m_enabled==false`→`Play/Update/Render`全てno-op。既定では`DrawEffekseer3D()`→`DxCoexistLayer::Draw()`も未初期化(g_ready=false)。→**結論=既定ビルドではゲームのエフェクトは表示しない(パーティクル非活性)**。現に描画されるのは`--dx11-coexist`オーバーレイ(自前カメラ)とprobeのみ。
- **DxLib経由の再接続可能性**：EffekseerForDXLibを戻せばWindow/Present=DxLib維持と整合するが、**native HDR/presentとは別経路**で、その交差点でE3黒問題同様のpresent順序問題が生じ得る(要検証・凍結対象の再燃回避)。案Aでは技術的に可能だが順序設計が必要。
- **ネイティブ共存設計(案のみ・実装しない)**：既存`DxCoexistLayer`規約(native前に`RenderVertex()`/後に`RefreshDxLibDirect3DSetting()`)に習い、**ParticleManagerを本番ゲームカメラ(b10供給済のviewProj)で描く**のが最小。追加で要るのは (a)本番フローで`ParticleManager::Enable(借用device)`+毎フレームUpdate/RenderをSystemDraw/HDR順序に挿入、(b).efkefcの精密再現なら**native .efk/.efkefcパーサ**or**.efk→preset変換ツール**、(c)`resources/*.png`を`NativeTextureCache`でSRV化。**依存範囲**=ComponentEffect+seam呼出4箇所+ParticleManager/ParticleSystem+DxCoexistLayer相当(新規ファイル1〜2)。

##### 5) エフェクト描画の実装方針(決定待ち・3案、今回実装しない)
- **案e1 ParticleManager preset運用(最小)**：Enableを本番フローへ展開、既存キーワードpresetで汎用FXを再現。.efkefcの精密再現不可。**難易度低・依存小**。完了条件=game窓でhanabi/hitがカメラ整合で描画+回帰全緑。
- **案e2 native .efk/.efkefcパーサ**：既存資産を解析しParticleSystem/新データへ変換。**難易度高**(形式パース)。完了条件=hanabi/hitが資産準拠の見た目で描画。
- **案e3 EffekseerForDXLib再接続**：ライブラリ復帰で最高保真。二重device禁止/HDR順序交差(E3類似)の検証必須。**難易度中〜高・リスク**。案A(描画DxLib残置)なら相性良好だがHDR順序解が必要。
- **推奨**：まず**e1**で本番描画回路を通す(低リスク・即確認)→FX品質が必要ならe2/e3評価。いずれも要ユーザー判断。

##### 今後の推奨実装順序(案A前提)
1. **エフェクト本番描画(案e1)**：ParticleManagerを本番ゲームカメラでEnable/Update/Render統合→game窓でhanabi/hit表示確認。
2. ~~**WoodenCrate決断+対応**：mv1用意 or FBX-first loader新設(純FBX=Halo統合の足掛かり)。~~ → **対応済(night19・E4-F)**: FBX-first loader=`TryRegisterFbxOnly`実装、静的FBX(WoodenCrate)を`--native-models`時MV1無しでnative描画・目視確認済。Halo統合の足掛かりにもなる(純FBX静的=同一機構)。
3. ~~**Crystal/shading強化**：`--pbr-probe`基準でnative shading強化(既定化は任意)。~~ → **対応済(night20・E4-G)**: GGX BRDFを`GameRender::DrawPbr`へ移植(`--native-pbr`既定OFF、Lambertは比較/ロールバック残置)、rough/metal map+scalar対応、実画面A/B確認。probeのtonemap非搬入に対しlight irradianceノブ追加。Crystal劇的改善はassetのrough/metal map導入待ち(機構は実装済)。
4. **Halo統合**：用途確認後native描画。
5. **全体回帰**：Debug/Release×flagマトリクス+probe(loop/coexist/skin)+scene-cycle均衡+長時間+ショット。

##### 次の実装工程と完了条件(次指示待ち)
- **工程A(推奨)=エフェクト本番描画e1**。前提確認=`ParticleManager`がゲームカメラのviewProj(b10相当)で正しくbillboardするか(現状probeカメラで検証済、ゲームカメラ整合は未)。完了条件=既定フローで借用deviceにEnable、`ComponentEffect`経由のhanabi/hitがゲームカメラ整合で描画、HDR/imgui順序を壊さない、回帰全緑(既定ON化なし)。
- **今回は棚卸し・方針記録まで。実装は次の指示を待つ。**

### 工程e1: ネイティブエフェクト本番描画(2026-12-10 night16、実装・検証済・既定OFF)
- **方針=案e1実施**：`ParticleManager`を本番ゲームフローに接続し、花火/爆発・ヒット/衝撃・火花を**既存HDRパス**で描画。Effekseer再接続なし／`.efk/.efkefc`パースなし／既存エフェクト資産の読み込みなし。**有効化は`--native-effects`のみ(既定OFF)**。確認用に`--e1-autofire`(非既定・非ゲームロジック・dev scaffoldのみ)を追加。
- **追加/変更ファイル**：
  | file | 変更 |
  |---|---|
  | `src/System/Graphics/NativeEffects.{h,cpp}` | **新規**。本番フローのbridge(`Init/Update/DrawPass/Reset/Shutdown/LoadPreset/Play`、フラグ解析) |
  | `src/System/Graphics/Particle.h` | `ParticleConfig`+=`initialBurst`/`emitDuration`(0=旧来無限で後方互換)、`Emitter`+=`elapsed` |
  | `src/System/Graphics/Particle.cpp` | `AddEmitter`で`initialBurst`を即時生成、`Update`で`emitDuration`到達時に`alive=false`でauto-kill |
  | `src/System/Graphics/ParticleManager.{h,cpp}` | `NativePresetFor`/`LoadNative`/`Reset`追加(`ConfigFor`=probe連続用は**維持**→既存probe回帰なし) |
  | `src/System/Component/ComponentEffect.cpp` | native `Load`/`Play`分岐 |
  | `src/System/SystemMain.cpp` | `Init`/`Update`/`DrawPass`/`Shutdown`接続 |
- **ParticleManager変更**：本番フローで`ParticleManager::Get().Enable(GetD3DDevice())`(借用device)。`NativePresetFor`はパス文字列→キーワードでburst preset選択(Explosion 220burst/dur0.35/warm・Hit 90burst/dur0.18/cyan・Spark 45burst/dur0.12・else generic 40burst/dur0.25)。`Reset()`=`m_sys.Clear()`+`m_instToEmitter.clear()`(シーン遷移で残留クリア)。`LoadNative`はパースせずpreset登録のみ。
- **カメラ/HDR接続**：`DrawPass`は`Scene::GetCurrentScene()`ポインタ変更で`Reset()`→`ComponentCamera::GetCurrentCamera().lock()`のview/projを`loadXM`→`vp=view*proj`(row-vector)、camRight/camUpは`XMStoreFloat4x4(vm)`の列(`_11,_21,_31`/`_12,_22,_32`)から抽出。HDR RT(`texture_hdr_.get()`)へ`DxLib::RenderVertex()`→`OMSetRenderTargets`+viewport/scissor→`pm.Render(dev,ctx,vp,camRight,camUp)`→`RefreshDxLibDirect3DSetting()`(E0共存規約)。SystemDrawでは`DebugDraw3D::Flush()`後・トーンマップ`SetRenderTarget(GetBackBuffer())`前=**blit前HDR描画**、imguiを壊さない。`ActiveCount()==0`なら即return(既定無効時は完全no-op)。
- **位置付け(設計要点)**：`ParticleManager::Play`は本来0,0,0連続エミッタで、PM有効時`EffectObject`はframe-1で自己解放→`PostUpdate→SetPos`は当たらなかった。よって**Play時に`GetOwner()->GetMatrix()`分解のワールド座標でburstを一発生成**し、残りはPM側で独立減衰=オブジェクト解放に非依存。
- **検証(Debug)**：`--native-effects --e1-autofire`で`Init enableOK=1`、`first draw active=220 rt=1 dsv=1 1280x720 camRight=(1.00,0.00,-0.00)`。スクショで中央に白い加算burst(core)→次フレームで暖色spriteへ拡散・減衰を**目視確認**(カメラ整合・HUD/モデル/グリッド無傷)。`--native-effects`単体=無triggerで無描画・安定(非活性確認)。Title=無particle・無クラッシュ。
- **メモリ**：in-game autofire約24秒 WS271.7→272.0MB/Priv358.2→358.5MB(ほぼ平坦=leakなし)。`--scene-cycle=8 --native-effects --e1-autofire`約36秒 WS609→602MB(減少後平坦)・skinned ActiveCount 5↔0で往復し`left=0 cycle done live=0`、Responding持続→**シーン遷移のReset+パーティクル上限が保持**。
- **検証(Release)**：ビルド0エラー(警告3件=`RenderProbe.cpp`既存・本件無関係)。`--native-effects --e1-autofire`で`Init enableOK=1`+`first draw active=220`=最適化ビルドでも描画経路実行をログで立証(短burstのタイミングでスクショは取り逃した)。
- **既知問題/限界**：
  1. 見た目はハードコードpreset近似で`.efkefc`精密再現ではない(案e1の性質)。色はHDR加算→トーンマップ後clampで白飛びコア(仕様許容)。
  2. **実際のgame trigger(hanabi/hit)を決定論的にスクリプト出来ていない**→目視検証はdev`--e1-autofire`+偶発in-game burst経由。`ComponentEffect`native分岐のgameplay trigger(爆弾/木箱/ノックバック)は今回手動強制していない。
  3. `--e1-autofire`はscaffold(本番では撤去 or 非既定維持。既定OFF=無害)。
  4. ParticleManagerは引き続き`resources/*.png`未使用(単色billboard)。
- **次の拡張候補**：(a)実際のtrigger経路回帰(bomb投擲→hanabi、crate破壊、hitノックバックを操作確認)。(b)`resources/*.png`を`NativeTextureCache`でSRV化し色/サイズカーブで近似(案e2寄りの小改善、パースはしない)。(c)案e2 native `.efk/.efkefc`パーサ(資産準拠外観が必要なら)。(d)`--e1-autofire`撤去 or `ParticleManager`既定Enable判断(ユーザー方針)。(e)burst多発時の`kMaxParticles`上限挙動の長期再確認。

### 工程e1.2: 実ゲームイベント発火のComponentEffect経由検証(2026-12-10 night17、実画面検証済・既定OFF)
- **目的**：e1で「未確認」だった実イベント→`ComponentEffect::Play`→NativeEffectsを、Debug/Releaseで実画面確認。
- **調査(file:line)**：
  | イベント | 発火元 | 経路 | preset |
  |---|---|---|---|
  | 爆弾爆発 | `Bomb::Explode`(PoyPoy_Bomb.cpp:117) | `ComponentEffect::Object::Create("hanabi.efkefc")`→EffectObject→`Construct→Load`→`Play`(native)→`NativeEffects::Play` | hanabi→Explosion |
  | 木箱破壊 | `Crate::Break`(PoyPoy_Crate.cpp:103) | 同上(`hanabi.efkefc`) | 同 |
  | 被弾 | `ComponentKnockback.cpp:155-164`(non-爆弾直撃時) | 同上(`hit.efkefc`, h:102) | hit→Hit |
  - **EffectObject解放→Stopでburstは止まらない**：`AddEmitter`(Particle.cpp:109)で`initialBurst`を即プール生成、`KillEmitter`(:124)はalive=falseのみ。1フレーム後releaseしてもburst粒子は各自lifetimeで減衰。`DrawPass`はシーン切替時`pm.Reset()`(NativeEffects.cpp:204-209)。
  - **木箱**：crateはInGame生成あり(InGame.cpp:52/Spawner)だが**WoodenCrate.mv1不在でモデル非描画**。Break自体は衝突で成立しうるが、実Break発火を今回強制できていない。
- **dev手段(NativeEffects.cpp・既定OFF・通常ロジック分離)**：`--e12-test[=hanabi/=hit]`が実gameと同じ**`ComponentEffect::Object::Create`**(=PM直呼び不可ルール遵守)を前方+上1.6s毎に発火。`--e12-spam`=0.08s毎(負荷)。
- **結果(証跡`.tmp/kilo/shots/e12_final/{dbg_hanabi,dbg_hit,dbg_hit_fade,rel_hanabi,rel_hit}.png`)**：hanabi/hitをDebug・Releaseとも**実画面burst目視確認**、hitはピーク→減衰消失まで確認。
- **負荷・安定性(実イベント経路)**：Debug rapid spam 24s WS~605MB平坦／`--scene-cycle=10` 27s WS~601.8MB平坦・毎回`cycle done live=0`(残留なし)／Release spam+scene-cycle 30s WS~503MB平坦・Responding持続。クラッシュ/フリーズなし。粒子はプール上限(4096)でバウンド。
- **判定=PARTIAL**：経路と実画面burstは両ビルド確認済。ただし**実game trigger自体(bomb/crate/knockback)はheadless環境で発火を強制できない**ため、検証は同一経路のdev発火による(架空triggerは作っていない)。最小追加案=既存devフックを「キー入力1回=実`Object::Create`1発」に拡張し対話操作で実trigger相当を打つ、あるいは実gameplayの自動投擲条件を整える(要ユーザー判断)。

### 工程e1.3: 実ゲームイベントハンドラの直呼び出し検証(2026-12-10 night18、Bombのみ実画面検証済・既定OFF)
- **目的**：e1.2の`Object::Create`直呼びではなく、**実gameイベントハンドラ**(`Bomb::Explode`等)を呼んで実爆発がNativeEffectsへ届くことを確認。
- **実装**：`src/Game/InGame.cpp`の`InGame::Update()`にdev`--e13-test`(既定OFF)。`Input::IsKeyDown(KEY_INPUT_B)`+30fクールダウン(連射/多重発火防止)で`Scene::Object::Create<PoyPoy::Bomb>()`→**実`Bomb::Explode()`(public)直呼び**。devログ=`e13_bomb.log`(独立append)。既存dev flag(`--e1-autofire`/`--e12-test`/`--e12-spam`)と`--native-effects`(既定OFF)は不変。
- **配置の正直な注意**：初期は`ComponentCamera`のview行列から前方配置を試みたが、scene-Update位相では`GetViewMatrix()/GetPosition()`が**ゼロ(DIAG実測, owner名は正しく`Camera`)**。本ゲームは`ComponentCameraTopDown`が毎フレーム自前でビューを組み立てグローバル/`DebugDraw3D::SetViewProj`へpushし、`ComponentCamera::mat_view_/position_`は未算出。`DebugDraw3D`にgetter、TopDownにeye/target getterが無いためUpdate位相で前方ベクトルを安全に取得不可。よって**固定トップダウン視軸(注視中心(0,0,55)直上`(0,25,55)`)**へ配置(画面上中央確定・キャラは爆風半径45外)。
- **結果(証跡`.tmp/kilo/shots/e13_final/e13_{dbg,rel}_{base,0..9}.png`)**：base=効果なし→Bで爆発出現→frame3/4で**減衰**。Debug=frame0に`Blast`WireSphere(オレンジ,半径45)+hanabi加算glow、frame3でblast球消・hanabi粒子暖色クラスタへ減衰(全キャラ80/80=爆風外)。Release=hanabi白熱puff出現→frame4暖色glow減衰(Debug-onlyのWireSphere不出)。両ビルドで**実`Explode()`→`Blast::Spawn`+`ComponentEffect::Create("hanabi")`→NativeEffects到達/可視/減衰**を確認。
- **既定回帰**：無flag起動25sでALIVE・Responding=True・`e13_bomb.log`**不出**=フック完全不活化(通常ロジック無影響)。
- **未実装(安全制約)**：**`Crate::Break`(PoyPoy_Crate.h:33=protected)**は`IsArmed()`要求のcrate自`contact_func_`(PoyPoy_Crate.cpp:66-73)経由のみで、外部直呼びには`Throw`(game状態書換)+合成`HitInfo`を`OnContact`(public)へ渡し、Break内`Scene::Object::Release(SharedThis())`がOnContact実行中に走る=**寿命リスク**。既存ロジック改変 friend/公開アクセス要)。`ComponentKnockback::OnKnockHit`(public)も`hit_collision_`に**armed・水平速度>0.01・非爆発のTHROWABLE**実投げ物を要求し、合成HitInfo組み立て+`Character::ApplyDamage`(死亡→除去リスク)を伴う。いずれも**ロジック改変/live game状態の合成改変**=本工程の安全制約と両立せず未実装(指示=安全に呼べない場合は実装せず報告)。
- **残検証事項**：実プレイの投擲→着弾によるcrate実Break/knockback実被弾による実発火は今回未再現(操作自動化が必要)。次=承認済みdevアクセス追加で実Break直呼び、または実投擲操作の自動化。

### E7: 旧DxLib描画経路の整理
- 残置DxLib(MV1 coll等)の最終方針決定、`Precompile.h`のDxLib include/色定数整理、Sampleシーン群(デモ用=移行対象外 or 凍結)の扱い、CHANGELOGへ完了記録。

#### E7実施結果(2026-12-11 night21) — **整理・文書化のみ(実装なし・コミットなし)**
- **範囲**: 案A(night15採用)前提で「DxLibを残す機能と残置理由」「Sampleシーンの扱い」を明文化したのみ。コード・ビルド・フラグ既定・`Precompile.h`include/色定数は**一切変更していない**。**E7=DxLib完全撤去工程ではない**(案A維持)。残置設計判断も変更していない。

##### 1) DxLib残置方針の明文化(既存判断の記録のみ)
| 残置機能 | 残置理由 | 今後の扱い |
|---|---|---|
| Window/HWND・メッセージループ・Device/Context/SwapChain/BackBuffer・`ScreenFlip` | 案A採用(`§方針決定` night15)。`DxLib_Init`=device供給者(**二重device不許可**)、HWND=imgui win32(`ImGui.cpp:217`)/InputMouse/MessageBoxの所有主、`ScreenFlip`=present(`WinMain`) | **恒久残置(案A)**。E6(案C)は碰撞Jolt/render parity/E3黒等の前提未解決で**保留**。E6まで変更不要 |
| MV1衝突判定/Raycast(`MV1CollCheck_Line/Capsule`・`CollResultPolyDimTerminate`・`ComponentCollision*.cpp`・`Scene.cpp:1644` raycast・`SetWireFrame`/ReferenceMesh) | 衝突=ゲームロジック本体(**変更しない**)。Joltクエリ無ヒットバグ(§9-1)未解決。E4案aで「描画native化と衝突DxLib残置は技術的に独立」実証(`:213`) | **残置(案a)**。E6前にJolt解決が本来必要だがユーザー判断まで凍結。判定は従来動作維持 |
| `Model.cpp`のMV1由来モデル生成基盤(`MV1GetTriangleList*`/`MV1Get*Material`等) | MV1 handle起点で頂点/マテリアル構築。nativeの`TryRegister`もfit/AABB元としてMV1 handleを消費(`:367`)。純FBXのみはE4-F FBX-firstで**静的のみ**対応済 | **残置(案A)**。nativeモデルもこの基盤/MV1ハンドルを共有(衝突・エディタgizmoと) |
| DxLib `animation_` アニメ論理(`Animation.cpp:517/533` MV1LoadModel・`MV1AttachAnim/SetAttachAnim*`) | night10b方針=DxLib `animation_`が**ロジック源**。native clipは.fbxsibling+mirror | **残置(ロジック源維持)**。nativeは描画/再生ミラーのみ(`ComponentModel`) |
| `ComponentTransform`ノードAPI(`MV1GetFrameNum/Name/LocalMatrix/LocalWorldMatrix/SearchFrame`) | エディタgizmo依存(`:368`) | **残置(エディタ機能)**。本編描画非依存 |
| MV1描画側のテクスチャ・描画状態(`SetUseTextureToShader(11)`/`GetColorU8(4)`/`SetUseLighting(22)`/`SetLightEnable(16)`等・色定数`GetColor(87)`) | nativeモデルはE4-C共有device SRVとは別に、MV1描画/デバッグはDxLibテクスチャ路。色定数87所は巨大churn | **残置**。E5-B棚卸し#10①②で**低優先=E7掃除候補**。**今回対象外**(色定数整理は別途指示) |
| `RenderVertex()` / `RefreshDxLibDirect3DSetting()` | native描画前にDxLib保留flush・後に状態復元(§8共存生命線) | **恒久維持・削除しない**。これらは「削減対象でなくブリッジ」 |

##### 2) Sampleシーンの扱い(実測・file:line)
- **一覧**: `src/Sample/` のScene*系(SceneSample/SceneTest1/2/SceneTest*/SceneShader/ScenePhysics*・ScenePhysicsLayer/SceneInputKey・Pad/SceneAnimation*・SceneAnimationOverride/SceneCharacter/SceneFps/SceneEmpty/SceneWater/SceneVelocityBuffer/SceneEaseCurve/SceneConstantBuffer/SceneObjectTracking/SceneAttachModel/SceneTestProc/SceneTestCollision)＋`src/Sample/Tutorial/`(Tutorial_01..13)＋`src/Sample/GameSample/Scenes/{TitleScene,OverScene,GameScene}`。
- **ビルド**: vcxprojに`src\Sample\...`が含まれる(計上85箇所)→**コンパイル・ TypeInfo名前ツリーに登録**され、名前で解決/エディタ選択可能。
- **ゲーム本編参照**: **無し**。起動=`data/Game.ini [Scene] Start="PoyPoy_Title"`(ゲームシーン)。本編遷移=`PoyPoy_Title→InGame→PoyPoy_GameOver→PoyPoy_Title`(`PoyPoy_Title.cpp:42`/`PoyPoy_GameOver.cpp:42`)で全て`src/Game`。`GetScene<>`照合でも**SampleはSample同士の参照のみ**(GameSample三者/SceneTest1→2/SceneTestChangeScene↔2/Tutorial自前)。
- **唯一の機関参照**: `SystemMain.cpp:338`=`Game.ini Start`解決失敗時のフォールバック`CreateInstanceFromName("SceneSample")`。→Sampleビルド中は有効なセーフティ、**削除不可の根拠**。
- **判断**: **デモ・検証用途＝ゲーム本編移行対象外**。実コードと参照関係で裏付け。凍結/削除の実施は**要ユーザー判断**(今回=文書のみ。削除は行わない)。SystemMainフォールバック依存のため現状維持が要安全。
- **観察(要確認・非Sample・今回未接触)**: `src/Game/test.cpp`(`vcxproj:515`でビルド)に`PoyPoy_Title`重複宣言(`PoyPoy_Title.cpp`と同名)。デッド/スキャッチの可能性→**要確認**(E7範囲外・触れていない)。

##### 3) E7の完了項目 / 未完了項目
- **完了(今回)**: ①残置DxLibの最終方針明文化(案Aで既決の判断を記録)／③Sample扱いの調査・根拠化と文書化／④CHANGELOG/PROGRESSへの本節記録。
- **未完了・今回外(指示)**: `Precompile.h`のinclude/色定数整理(87所)／Sampleの**実際の凍結 or 削除実行**(要ユーザー判断)／残置DxLibコード削減自体(案A＋render parity/E6前提で不可)。E7の残置設計は変えていない。

---

## 7. 技術リスクと回避策(未解決)
1. **Joltクエリ無ヒット**(board実証: static/kinematicがcastRayで無ヒット)→ E4案aで回避(衝突DxLib残置)。E6前に解決必須。
2. **DxLib内部state/queue**: native描画の挿入位置ごとに`RenderVertex()`+`RefreshDxLibDirect3DSetting()`が必要。E0で両順序をスクショ+数値で確定し、以降の規約として固定。
3. **CB slot競合**(DxLib経由b4/b10/b11 vs 新層b0): E0で実測。衝突時=新層slot移動(軽作業)。
4. **HDR期間中のDxLib描画**(grid)の正確性: 現状gridがどこへ出るか未検証(E0で確認)。
5. **マテリアル/影**: E4ではGameRender簡易shadingで開始、影(Deferred)は別途。`--pbr-probe`(specRatio 2.77)が移植基準。
6. **日本語フォント**: HUD置換(imgui meiryo)は既存、DxLib `DrawString`の日本語はDxLibフォント設定次第→置換で消える(記録)。
7. **probe群**: `--dx11-*`は独立device運用のため本番置換の影響を受けない=回帰テストとして信頼可。

## 8. 恒久ルール
- Device/SwapChain二重生成なし(最終E6までDxLib device共有)。`RendererDX11`はE6専用。
- native描画: 前`RenderVertex()` → self state → 描画 → `RefreshDxLibDirect3DSetting()`。
- DxLib tex slot 0-2のみ(DxLib側使用時)。
- HDR/ToneMapping順序: HDR clear→scene→blit→(imgui)→flip。native描画は原則**blit後のbackbuffer**目標。
- 各段階でini/defineフラグによる旧→新切替と旧コード残置(ロールバック可)。
- 入力/衝突ロジックをE5/E4ゲート前の段階で変更しない。
