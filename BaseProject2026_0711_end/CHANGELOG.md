# CHANGELOG — BaseProject2026_0711

## 2026-12-12 (04-B) — Stage4 E4: **IBL クラッシュ原因の隔離と緩和(UNORM キューブマップ修正)** — **調査・修正・検証済(コミット無し・残存はドライバレベル)**
### 目的
- `--native-ibl` 有効時に発生する NVIDIA D3D ドライバの intermittent Access Violation を隔離・緩和(Task04-B)。制約=IBL 挙動維持(`SampleLevel` 撤去しない)/BRDF・NormalMap・Crystal・Shadow 保存/既定 OFF 維持。
### Phase1 原因隔離(実験)
- FLOAT キューブマップ(`R16G16B16A16_FLOAT`)を一時復元し SkyColor radiance を [0,1] クランプ。ビルド 0W/0E・IBL active(meanLum 122.0)。クラッシュ 3/24(12.5%)・同一フォルト offset → **HDR radiance(>1.0)はトリガーではない・キューブマップのフォーマット/サンプリング経路がトリガー**。
### Phase2 修正(`src/System/Graphics/EnvironmentIBL.cpp`)
- `kCubeFmt = DXGI_FORMAT_R8G8B8A8_UNORM`・`kBytesPx = 4`。`BuildSky` は float radiance を RGBA8 バイトへ変換(`toByte` クランプ+`*255+0.5`)・mip-major バイト `initData`(`SysMemPitch=w*4`・`SysMemSlicePitch=w*w*4`)。SkyColor [0,1] クランプ維持(mip ダウンサンプル前に sun をクリップ)。SRV/sampler/CB は不変。
- **明るさ補正**: `--ibl-intensity` 既定 `0.5f`→`0.85f`(UNORM が HDR sun をクリップし IBL-ON が IBL-OFF より暗かったため)。実測 ON 77.5 vs OFF ~74.9 → 回帰解消。`ambScale` は `0.45f` 据え置き。
### クラッシュ実測(全フォルト同一: `nvwgf2umx.dll` v32.0.16.1088・`0xc0000005`・offset `0x1546799`)
- FLOAT 累計 8/67≈12%、FLOAT+クランプ 3/24(12.5%)、**IBL-OFF 制御 0/24**(→IBL 固有)、UNORM 最終 1/24+0/24+1/40=2/88≈2.3%(本セッション)+前回 0/40 → 2/128≈1.6%。UNORM は **~5-7 倍削減だが消滅ではない**。
### 検証(Phase3・最終ビルド)
- `--dx11-logs`→`e4_ibl.log`: `iblOn=1 intensity=0.85`・CreateTexture2D/SRV/sampler 全 `0x00000000`・`DONE active=1 envMipMax=6.0`=完全起動。
- IBL-ON meanLum 84.0(InGame)、IBL+Shadow+Crystal 併用 81.5=無クラッシュ・通常描画。FPS **196.64(max:200)**=基線圏内(~196-196.7)・性能劣化無。Debug/Release **0W/0E**。
### 決定/残課題
- **UNORM を採用(ユーザー決定)**: ~12%→~2.3%・IBL 品質維持・残存をドライバレベルとして文書化。ゼロ化には `SampleLevel` 撤去(roughness 基準の反射blur 劣化)が必要で「IBL 挙動維持」制約と矛盾。
- 残存 ~1.6-2.3% クラッシュ=ドライバレベル(NVIDIA `nvwgf2umx.dll` のキュブマップ `SampleLevel` 経路)。根本対策はドライバ更新/別GPU再検証/ドライバレベルデバッグ要。既定ユーザーは無影響(opt-in・既定 OFF)。
- scene randomization(`random_device`)で pixel-perfect A/B 不可・intensity 0.85 は実測3点トレンド由来。
- NOT TESTED: GPU counter、実行時 window resize、全シーンマトリックス。

## 2026-12-12 (night30c / 04) — Stage4 E4: **IBL・環境反射(手続き生成スカイキュブマップ) — dev flag `--native-ibl`** — **実装・中核検証済(Debug/Release・コミット無し・既知のドライバクラッシュ制限あり)**
### 目的
- native PBR(静的+スキニング+Crystal glass)へImage-Based Lighting(環境 diffuse+specular 反射)を追加。**既定OFF**(`--native-ibl`)、OFF時は既存PBRと完全同一(byte-identical)。既存BRDF(GGX/Smith/Schlick)/NormalMap/透過queue/Crystal屈折+Fresnel/Shadow Mappingは一切不変。
### 現状調査(Phase0)
- HDR/EXR/キュブマップアセット**無し**(2D .ddsのみ、skyは`TX_SampleGame_Sky001_D.jpg` 2D)。TextureLoaderはGDI+ 2D専用(WIC無)→**候補A: 手続き生成スカイキュブマップ**(自己完結、mip box-downsampleで近似prefilter、`GenerateMips`不使用)。
- SRV/CB/sampler空き確認: 静的+スキニング=**t6+/s2+/b2+**、glass=**t7+/s3+/b3+**が空き。静的+スキニングは同一device借用→**シングルトンIBL manager**可行。
- `PbrShadeDirectS`のambはscalar(`baseCol*amb`)→IBL diffuseは既存ambと二重加算回避のため`ambEff=material.z*iblAmbScale`へ。Crystalは環境反射無→IBLで追加。static/skinned PSは既にworld nrm+wpos+CB eyePos保有→VS変更不要(V/RをPSで計算)。
### 実装(4ファイル・IBLは既定OFF)
- **`EnvironmentIBL.{h,cpp}`新設(シングルトン)**: `Get/Init(device,ctx)/Shutdown`。6面手続き生成スカイキュブマップ=`R16G16B16A16_FLOAT`・64²/面・**7 mips**(CPU box-downsampleチェーン)・**mip-major InitialData**(index=mip*6+face、face-upload制限とshort-InitialData OOBを回避)。SkyColor=Y-down(upness=-dy) zenith(0.16,0.32,0.56)/horizon(0.54,0.62,0.72)/ground(0.06,0.07,0.09)+sun disc(normalize(0.35,-1,-0.4)、glow=pow(sd,16)*0.30、core=pow(sd,400)*4.0)。**BuildSky失敗時`iblActive=false`強制**(flag=0/ambScale=1)でnull SRVサンプリングを回避しbyte-identical維持。SRV=TEXTURECUBE(MostDetailedMip=0・MipLevels=7)、sampler=MIN_MAG_MIP_LINEAR/CLAMP/MaxLOD=7。`IblCB{iblOn,iblIntensity,iblAmbScale,envMipMax}`(16B・**常にbind**、既定flag=0)。
- **`PbrShading.h`**: `kFlagIbl`/`kFlagIblIntensity`/`kFlagIblAmb`、`IblCombine`(FragLib・F0=lerp(0.04,baseCol,metal)、FSchlick、diff=diffCol*baseCol*(1-metal)、return (diff+specCol*F)*intensity)、`IblTail()`(ambEff+ibl、`if(iblOn>0.5)`ゲート、diffuse=tEnv.SampleLevel(sEnv,N,max(envMipMax-2,0))、specular=tEnv.SampleLevel(sEnv,reflect(-V,N),rough*envMipMax))。
- **`GameRender.cpp`**: `kIblHdr`(b2/t6/s2)+`kIblHdrGlass`(b3/t7/s3)、flat/TBN/glass 3PSへ`+kIblHdr`/`+IblTail`/`c=...+ibl`、`DrawPbr`へIBL bind(t6/s2/b2・envSrv/smp/cb非null時のみ)、`DrawPbrGlass`へ(t7/s3/b3)、`Init`/`Shutdown`で`EnvironmentIBL`初期化/解放。
- **`SkinnedRenderer.cpp`**: inline IBL decl(b2/t6/s2)、`IblTail`、`DrawPbr`へIBL bind(t6/s2/b2)。
- flag既定: `--native-ibl`(OFF)、`--ibl-intensity=`(**0.5**・Phase4 tuningで1.0→0.5)、`--ibl-amb=`(0.45)。
- **診断logg**: `--dx11-logs`ゲートで`EnvironmentIBL`→`e4_ibl.log`(Init/BuildSky各ステップ HRESULT)、`GameRender`→`e4_native_models.log`(Init入場・PBR PSコンパイルerr・IBL呼び出し)。既存`texLog`/native model logと同一パターン(通常run無影響)。
### 検証(証跡画像は都度削除)
- **アクティブ確認**(`--dx11-logs`→`e4_ibl.log`): `iblOn=1`・CreateTexture2D/SRV/sampler/CB全て`S_OK`・`DONE active=1 envMipMax=6.0`=IBL完全起動。
- **OFF byte-identical**: 既定(OFF) meanLum 74.7〜78.1≒基線76、**0/8クラッシュ**=無変更(ambEff=material.z・ibl=0)。
- **IBL加算**: ON>OFF方向性確認(scene randomizationで幅あり: 88〜163)。
- **回帰**: Lambert(`--no-native-pbr`)OK、Shadow(`--native-shadow`)OK、IBL+Shadow併用OK(共存・148.0)。FPS ~196(基線圏内)=性能劣化無。
- **ビルド**: Debug/Release **0エラー**(警告5=既存RenderProbe/AssimpProbe/JoltPhysics)。
- **NOT TESTED**: GPU counter、実行時window resize、全シーンマトリックス再実行。
### 残課題/制限(重要)
- **既知のドライバクラッシュ**: `--native-ibl`有効時、NVIDIA D3Dドライバ(`nvwgf2umx.dll` v32.0.16.1088)がaccess violation(`0xc0000005`・固定offset 0x1546799)でintermittentlyクラッシュ(**~27%**、OFF時**0%**)。IBLキュブマップサンプリング中。全リソースは正当(S_OK)のためドライバレベルの問題。opt-in flag(既定OFF)のため既定ユーザーは無影響。根本対策はドライバ更新/別GPU再検証/ドライバレベルデバッグ要。
- **blow-out(明るすぎ)**: 金属/明るいシーンはbright(meanLum 163@intensity0.5)。tonemapパス無のためHDR sunradianceを制限(intensity 0.5、sun core 4、glow 0.3)で緩和(对象はdetail維持)。`--ibl-intensity`で調整可。
- **scene randomization**: `random_device` seed(`PoyPoy_Spawner`/`Crate`/`NpcWander`/`Particle`/`HelperLib`)のためpixel-perfect A/B不可(meanLumはscene依存)。Tuningはbest-effort。`srand`固定でもrandom_device影響で Scenes は非決定論。
- GPU counter=NOT TESTED。実行時window resize=NOT TESTED。

## 2026-12-12 (night30b / 03-B) — Shadow Mapping **床への影受け**: night30 shadow パイプライン潜在バグ3件解消(dev flag `--native-shadow`) — **実装・検証済(Debug/Release・コミット無し)**
### 目的
- 03-B「床への影受け対応」。調査で**床(PoyPoy_Ground = moon.mv1 handle=1)は元々native**であり、shadow レシーバとして既に関連付け済みと判明(タスク前提「床はDxLib描画で影受け不可」は**誤**)。よって受者plane新設(案A)や床のnative化(案B)は**不要**。実際のブロッカーは night30 shadow パイプライン自体の潜在バグ。
### 現状調査(Phase0)
- 合成順序: `SystemMain.cpp:540`でDxLibシーン(床含む)をHDR RT+エンジンDSVへ描画→`:571`の`NativeModelRegistry::DrawPass`が同一HDR+DSVへ描画→tonemap blit。nativeとDxLibは深度を共有しblend可能。
- 床=moon.mv1(handle=1, mat 'moontex', opacity=1.0)は不透明casterかつreceiverとして登録済み。lightVP/DSV/SRV/CBの配線は全て正常(CPU側で検証済: srv/cb非null・begin=1・flag=1)。
### 実装(3ファイル・shadowは既定OFF=`--native-shadow`)
- **ポラリティ修正**(`PbrShading.h` `ShadowVis`): `SampleCmpLevelZero`(LESS_EQUAL)はoccluded=1.0を返すためvisは**occlusion率**。旧コードはvisibility倍率として直接使用→**反転**(影領域が全光・被光領域が暗転)。`return 1.0 - vis*(1.0/9.0)`(visibility)へ修正。静的3PS+スキニングPSで関数を共有のため一括解消。
- **ortho深度リマップ**(`GameRender.cpp` kShadowTail / `SkinnedRenderer.cpp`): clip z[-1,1]をdepth texture[0,1]へ写すviewport変換が欠如し全レシーバがLIT判定されていた。`lp.z/lp.w*0.5+0.5`へリマップ。
- **bias既定**(`NativeModelRegistry.cpp`): 床自身もcasterのため正biasは自己shadowを引き起こす。`0.15`→`-0.002`(ライトレンジ400 unitsに対しキャラ高さ≈0.005)。`--shadow-bias=`で実行時調整可。
### 検証(証跡画像は都度削除)
- **分岐アクティブ**: 緑マーカーデバッグで`--native-shadow`時にstatic PBR約75%が緑=分岐実行・flag=1がシェーダへ到達を確認。
- **bias到達**: shadowBiasをGチャネルへ可視化→bias=+10でG高・bias=-10でG低=CB bindとレイアウト(flag@offset68)が正常。
- **影の落地**: grayscale可視化で既定bias時、床は**約78% lit + 約14% shadow**(キャラ影が床へ落地)。ポラリティ反転なら約78%が暗転するが、lit主体を確認=正方向。
- **回帰**: 既定PBR(shadow OFF) meanLum 75.7≒基線76.0=無変更(全編集はshadow分岐内のみ)。Debug/Release **0エラー**(警告5=既存RenderProbe/AssimpProbe/JoltPhysics)。
- **NOT TESTED**: GPU counter、実行時window resize、全シーンマトリックスの再実行。
### 残課題/制限
- shadowは**既定OFF**(`--native-shadow`)。既定ON化は製品判断のため未実施。
- bias極端値(±10)のluminescence順序はシーンランダム化ノイズでinconclusive(影の落地自体はgrayscale可視化で確認済)。
- ortho extent(120)外のgeometryはunshadowed(border=lit)=既知の制限。

## 2026-12-12 (night29) — Stage4 E4: **Crystal専用 Screen-Spaceガラス(背景コピー屈折+Fresnel) — dev flag `--native-crystal-glass`** — **実装・検証済(Debug/Release・コミット無し)**
### 目的
- night28の透過基盤を壊さず、Crystalのみ背景の屈折・Fresnel反射を使うガラス表現を追加。**既定OFF**(`--native-crystal-glass`)、OFF時は既存Crystal描画と完全同一。Crystal以外/既存PBR・NormalMap・透過queueは一切不変。Refraction+色+Fresnel+Emissive定数は起動時CLI調整可(`--glass-refr= / --glass-mix= / --glass-fres= / --glass-emis=`)。
### 現状調査(Phase0)
- **背景コピーは既存構成で可能**と確認: HDR RT=`SystemMain.cpp:367` `Texture(1280x720, R16G16B16A16)`、`Texture::d3dResource()/srv()/rtv()`getter済、MSAA無。→`CopySubresourceRegion`でSRV専用コピー先へGPU直コピー(shader不使用=RT/SRV競合無し)。NormalMapはTBNで得たworld Nの(x,z)を俯瞰カメラのscreen offsetへ流用可。
- 描画タイミング: Crystal(opacity=1.0不透明)を屈折させるには「全不透明(静的+スキニング)描画後・透過queue前」が必要→**不透明ループでglass候補を遅延し、skinned opaque後に背景コピー→glass draw**へ移動(深度write・opaque blend=通常不透明と同一state)。既存不透明順/透過queue/sortは**不変**。
### 実装(3ファイル)
- `GameRender.{h,cpp}`: `kPsPbrGlassCode`=**kPsPbrTbnCodeのverbatimコピー**+glass末尾(t5=背景コピー、`off=float2(N.x,N.z)*refrScale`でscreen UVサンプリング→teal tint→`lerp(shaded, refr, mix)`+Fresnel rim`pow(1-NdotV,4)*fres`+e*emisScale)。`m_psPbrGlass/m_cbGlass(b1)/m_samplerClamp`は**Initでbest-effort生成**(失敗時null=全パスfallback)、`m_glassBg`(R16G16B16A16・SRV専用)は`PrepareGlass`で**遅延生成+解像度変化時のみ再生成**、毎frame再利用。`CrystalGlassReady()/SetGlassParams()/PrepareGlass(hdr,w,h)/DrawPbrGlass(...)`追加(全てfalse返却でcaller fallback可能)。
- `NativeModelRegistry.cpp`: `--native-crystal-glass`(**既定OFF**)+`--glass-*`4調整flag(既定 refr=0.10/mix=0.65/fres=0.45/emis=0.8)、loadMatDataでmaterial名"Crystal"のhandleを`g_glassHandles`記録、DrawPass opaque分岐でglass候補を`glass`vectorへ遅延、**skinned opaque DrawInto直後**に`PrepareGlass(hdr_rt->d3dResource(),w,h)`→glass draw(失敗時DrawPbr fallback=旧見た目)。`--no-native-pbr`/`--native-pbr-nonormal`ではglass無効(useGlass=false)をログで厳密確認(pass行0)。
### 検証(証跡=`.tmp/kilo/`)
- 見た目: OFF=`pbr_g2_off.png`(既存不透明Crystalそのまま)、ON=`pbr_g2_t1/g2_final.png`(背景がCrystal越しに歪み視認、青緑色維持、Fresnel輪郭反射、Emissive白飛び抑制、FPS196.5)。tune前後比較`t1`採用。
- 交互: Lambert+glass→glass無効(行0)✓、nonormal+glass→無効(行0)✓、`--dev-trans-alpha=0.5`+glass→night28透過queue動作のまま(glass介入無・クラッシュ無)✓。
- 回帰: Title OK、GameOver+Winner:Player OK(`pbr_g2_gameover.png`)、T1win/npc死亡連鎖OK、T2 damage 100→70(基線同)、`--scene-cycle=6`(scene再入場)+glass ON=WS543→527.0MB平坦・glass pass**1回のみ**=リソース再利用/リーク無、2P〜4P+NPC+UI=全shotで正常。
- ビルド: Debug/Release **0エラー**(警告3=既存RenderProbeのみ、新規0)。
- 性能: Release FPS glass ON **196.68** vs OFF **199.99**(上限〜197圏内、背景コピー1回/frame+同PS+追加サンプリング1本で差1.7%)、Debug 18.06(基線19.8圏内)。GPU=**NOT TESTED**(counter 0 instances)。alpha併用長時間=既存透過の長時間はPASS済、glass+効果粒子の同時撮りは未取得、実行時window resize再生成=ゲームにdynamic resize無のため**NOT TESTED**。
### 残課題/制限
- 屈折方向=world normal(x,z)の近似(固定俯瞰前提)。正屈折(IOR)は今後の課題。Fresnel=簡易pow(環境マップ無し)。glass適用条件=静的・TBNアセット(opacity>=0.995)のみ。背景コピー=半画面GPU copy/frame、解像度変更に自動対応(未実運用検証)。

## 2026-12-12 (night28) — Stage4 E4: **汎用透過描画システム(静的+スキニング統合バック-to-frontキュー)** — **実装・検証済(Debug/Release・コミット無し)**
### 目的
- Crystal透過/ガラス等の土台として、Opaque/Transparentの汎用分類と描画順・Blend/Depth Stateを整備。Crystal特化屈折・IBL・Shadow・ACES・Mask/Cutoutは**対象外**(Cutout=現状アセット/要件無しで不実装)。既存不透明/PBR/skinned/effects/UIは不変。
### 現状調査(Phase0・実コード)
- 静的側は**既に半分実装済**:`AI_MATKEY_OPACITY`→`MatData.base.w`、`DrawPass`内で`w>=0.995`不透明/それ以外trans分離、`g_dsNoWrite`(write off+LESS_EQUAL)+`g_bsAlpha`(SRC_ALPHA/INV_SRC_ALPHA=標準)キャッシュ済、PS3種は`return float4(c+e, tint.a)`でalpha供給済(`tint.a=baseColor.w×baseTex.a`)。ただし**全アセットopacity=1.0で未使用(実動作未検証)**、**skinned側はopacity概念ゼロ**(kWhite固定・PS alpha=1.0硬直・無ソート)、transソートtie-break無し、順序が`不透明静的→静的trans→スキニング(不透明)`=半透明後に不透明スキニングが描かれる欠陥あり。`SkinnedRenderer`は毎Draw自前`ds_`(write ALL)で外側状態を上書き。`NativeEffects`はblend/ds非触達(独立)。
### 実装(6ファイル・既存再利用優先)
- `NativeTextureCache.{h,cpp}`: `MaterialTextures.hasOpacityFactor/opacity`(AI_MATKEY_OPACITY共有読込)+log拡張。静的は既存読込(テスト済)維持で意味のみ共有。
- `SkinnedRenderer.{h,cpp}`: Lambert/PBR PSのalphaを`baseColor.a×tint.a`/`tint.a`へ(不透明blend時は無影響)、`dsNoWrite_`追加、`Draw/DrawPbr`末尾`depthWrite=true`(既定不変)。
- `NativeSkinnedRegistry.{h,cpp}`: `Asset.opacity`(TryRegisterでFBX読込)、`DrawInto`を**不透明即描画+半透明返却**(`TransparentEntry{id,world,dist2}`)へ分割、`DrawTransEntry(id,...)`追加(呼び出し側がalpha blend+write off状態を束縛、rendererは自前no-write DS選択)、eye位置は呼び出し側(camera)渡しの共通規約。
- `NativeModelRegistry.cpp`: `DrawPass`=**不透明静的→不透明スキニング→(静的+スキニング半透明を dist2降順+確定tie-break(静的先→id昇順)で1キュー統合描画→既定state復帰**。opacity≤0.001は全パスでskip(描画しない)。既存のopaque描画順とblend/ds既定は不変。
- dev検証フラグ(**既定OFF**): `--dev-trans-alpha=<0..1>` =静的`Crystal*`材質(=Crystal/SmallCrystal両方)+スキニング`Player1`キャラのみopacity上書き。アセット/既存マテリアル値は一切変更せずランタイムのみ。
### 検証(正直記録・証跡=`.tmp/kilo/`)
- dev alpha=0.5(PBR): Crystal/キャラが床越しに透けblend・前景クリスタルがキャラを正しく遮蔽(FPS196.69)・alpha=0.5 LAMBERT(`--no-native-pbr`)透過動作(196.32)・alpha=0.5 nonormal(196.72)=全透過モードPASS。
- alpha=0.0: Crystal/キャラ完全非表示(skip)、非対象(木箱/リング/白cube)不変、クラッシュ無(196.68)。
- T1+alpha=0.5 戦況中撮: 半透明キャラ群が前景Crystal越しに正しくブレンド(ソート移動)、`winner='Player'`。効果との画面共存=同フレーム異常無(効果の発光瞬間撮りは未取得)。
- 既定(無flag)回帰: InGame不透明=night27と同視(キャラ不透明/Crystal不透明/FPS196.67)、Title OK、GameOver(`pbr_g8_gameover.png`)OK、scene-cycle=6+95s=WS596.5→580.2→580.2MB平坦(リーク痕跡無)、T1win=`Player`/T1npcwin=`NPC0`、T2=同時pick/throw+damage 100→70(基線同)。
- ビルド: Debug/Release **0エラー**(警告は既存RenderProbe/AssimpProbeのみ、新規0)。Debug FPS 19.78(基線20.34と同水準)。Release FPS=既定**196.67** vs Lambert**196.71**(〜196.7上限)。GPU=NOT TESTED(counter 0 instances)。alpha=0.5の長時間実行=NOT TESTED(devのみ・既定構成の長時間は上記PASS)。
### 残課題/制限
- Mask/Cutout 不実装(アセット/要件無し。実装余地: 既存PSのalpha供給経路に1行clip相当可)。
- opacity読込=material #0のみ(静的同様、マテリアルスロット毎には非対応)。
- ソート基準=インスタンス中心(大物件は中心距離で逆順化しうる=既存手法の既知制約)。alpha=非premultiply(標準SRC_ALPHA、屈折/加算合成は次段階)。
- dev上書き対象は固定名(Crystal*/Player1)。ガラス等の実アセット用意は今後の課題。

## 2026-12-12 (night27) — Stage4 E4: **PBR既定ON化(静的+スキニング)+`--no-native-pbr` global opt-out** — **実装・検証済(Debug/Release・コミット無し)**
### 目的
- 最終品質監査(全シーン×4モード比較/マテリアル監査/shader等价性/回帰/性能、すべてPASS)に基づく**PBR既定ON化の実施**。静的PBR(night20/26)+スキニングPBR(Phase3)を通常起動の標準描画へ昇格。既存Lambertへの戻し手段を新設。BRDF/マテリアル値/180°補正/アニメ/初期化基盤は**一切変更無し**。
### 実装(4ファイル)
- `PbrShading.h`: `kFlagNoPbr=L"--no-native-pbr"`+`PbrDefaultEnabled()`(=`!FlagPresent(kFlagNoPbr)`)追加=両registry共有の単一判定源。
- `NativeModelRegistry.cpp`: `g_pbr = g_flag && PbrShading::PbrDefaultEnabled()`(旧`g_flag && (--native-pbr 有無)`→既定ON化)。amb 0.55/light4.0/rough0.35/metal0.0/`--native-pbr-nonormal`既定=不変。
- `NativeSkinnedRegistry.cpp`: `g_pbr = g_flag && PbrShading::PbrDefaultEnabled()`(旧`g_flag && (--native-skin-pbr 有無)`→既定ON化)。`--native-skin-pbr-nonormal`既定=不変。
- `NativeModelRegistry.cpp::DrawPass`: **既存結合バグ修正**: `ok`が`g_flag`必須だったため`--no-native-models`時にskinned描画キューが一切ドレインされず**キャラ全消え**(実測で発見、変更前は同挙動)。`(g_flag || NativeSkinnedRegistry::HasPending())`へ(夜10bの既存コメント「queue may exist even when static flag is off - DrawInto early-outs when empty」の設計意図通り)。**既定起動(`g_flag=true`)では条件真値=旧式と同値**。`--native-pbr`/`--native-skin-pbr`は後方互換のため受理(no-op化、`--no-native-pbr`併用時はopt-out優先=実測確認)。
### 優先順位(仕様)
1. `--no-native-models`/`--no-native-skinned`(基底opt-out、Lambert/PBR無関係にそのnativeパス自体停止)> 2. `--no-native-pbr`(静的+スキニングのPBR両方Lambertへ)> 3. 個別指定(amb/light/rough/metal/`-nonormal`)=意味維持、全体opt-outに優先せず。
### 検証(正直記録・証跡=`.tmp/kilo/`)
- **ビルド**: Debug/Release 0エラー・新規警告0(night26既存警告も出ず)。修正後も再ビルドPASS。
- **6起動モードマトリクス(Release InGame、視覚+meanLum)**: 既定=PBR+PBR(69.4/74.1帯)・`--no-native-pbr`=Lambert+Lambert(100.9≈Lambert基線100.7)・`--no-native-skinned`=静的PBR+キャラDxLib旧・`--no-native-models`=静的DxLib+**キャラPBR(修正後再撮影PASS、修正前はキャラ消え)**・`--no-native-pbr --no-native-skinned`=Lambert静的+キャラDxLib・`--no-native-pbr --no-native-models`=静的DxLib+キャラLambert。`--native-pbr --native-skin-pbr --native-skin-pbr-nonormal`=74.3(PBR互換)/`--no-native-pbr --native-pbr --native-skin-pbr`=100.1(Lambert=opt-out優先)。
- **回帰(既定=PBR ON)**: Title/GameOver表示正常(GameOver=300ms連写i=15で捕捉`pbr_g3_gameover.png`)、scene-cycle=6+95s=WS597.3→582.0→582.0MB平坦(リーク痕跡無)+`pbr_p6_cycle.png` Title正常、キャラ180°補正/しわnormal/水晶facet/白rim無し=既監査と同、2P〜4P面板HP正常、T1win=`winner='Player'`/T1npcwin=`winner='NPC0'`、T2=1P/2P設定+同時pick/throw+damage=p2 100→70(**night26基線ログと同内容**)。
- **性能(Release InGame 25s)**: FPS 既定PBR=**196.66** vs `--no-native-pbr`=**193.74**(〜196.7上限帯=差なし、night20系列基線196.7同)。CPU time(25s窓)=24.4s vs 22.4s。WS=521.8MB vs 521.5MB。**GPU負荷=NOT TESTED**(本機`GPU Engine`counter 0 instances=取得不能、FPSからの推定無し)。Debug=0E/FPS20.34(基線20.69と同水準)。
- Game.ini=テスト後SHA256一致復元済(`E883...6138E`)。コミット/push/branch無し、E3凍結維持、入力/衝突/GameManager/アセット無変更。
### 未解決/留意
- `--no-native-models`+DxLib静的時のキャラ位置合わせ=既存legacy経路の動作として記録のみ(既定路に無影響)。GPU負荷はcounter入手可環境で再測定推奨。

## 2026-12-11 (night26) — Stage4 E4 Phase2+: **静的PBR接線空間Normal Map対応(`--native-pbr`系列内・`--native-pbr-nonormal` A/Bトグル)** — **実装・検証済(Debug/Release・コミット無し)**
### 目的
- night20 PBRのCrystalに詳細/凹凸深度を付与。night23で確認した「`Crystal_1_Normal.png`は在るがBRDF不使用(`NativeTextureCache`はNORMALSを読まない)」を実配線。**対象=静的PBRのみ**(Lambert/`SkinnedRenderer`/各フラグ既定は無変更)。
### 実装(4ファイル)
- `GameRender.{h,cpp}`:
  - `LoadMesh`に`aiProcess_CalcTangentSpace`(assimp MikkTSpace)+頂点毎**Gram-Schmidt**直交化(albedoサンプリングと同じassimp由来UV軸=アライメント保証)+退化頂点保護→VBへタンジェント/バイタンジェント**インターリーブ保存**(`GameMeshVert` **32B→56B**、+6 float。skinnedは独立loaderで非影響)。
  - tangent PBR変換を静的専用追加: `kVsTbnCode`/`kPsPbrTbnCode`+`m_vsTbn`/`m_psPbrTbn`/`m_layoutTbn`(TBN VS→PS、normalはt4スロット)。デコードは**OpenGL green=Y-up前提**(`B=cross(N,T)`の向きの根拠=albedoと同一UV由来フレームから文書化。見た目で符号反転はしていない)。
  - `DrawPbr(...)`に`normalSrv`追加: **nullptr=従来flat-normalパスとビット同値**(非PBR/非normalアセットは無影響)。
- `NativeTextureCache.{h,cpp}`: `MaterialTextures.normalSrv`+`LoadFromMaterial`が`aiTextureType_NORMALS`読込(FBX"NormalMap"層=このassimpビルドではNORMALSスロット=実行ログで確認)、`aiTextureType_HEIGHT`フォールバック。
- `NativeModelRegistry.cpp`: `MatData.normalTex`をopaque/transparent両キューへ供給+**`--native-pbr-nonormal`**(検証用devトグル=PBRパス内でnormal map off相当。既定=使用)。
### アセット実測(捏造無し)
- `Crystal_1_Normal.png` = **4096×4096・24bpp RGB(alpha無し)**・`.fbm`内(`RPG CRYSTALS\SHARED TEXTURES\...`→`Crystal.fbm/`へログ解決OK、SmallCrystal共有)。Player1 `NormalWizardBody.png`もキャッシュ読込(**skinnedパスは非使用=無変更**)。`R3b/R4b/R6`で`texNormal->1`=3。R4b(nonormal)でもロードされるのはキャッシュのみでdispatch無効のため。
### 検証(正直記録)
- **視覚A/B(同一カメラ不可=プレイヤー徘徊→見掛上のカメラ毎ラン漂移・正直記録)**: X35(nonormal) vs M35(normal)=同一Crystalが**flat facet鋭利→連続bump陰影**へ、かつ面を跨いで連続=**tangent seam/反転無し(TBN向き検証済=外観推測ではない)**。amb0.55(X55/M55)も同じ傾向。black hole/NaN/white clip無し。証跡=`E4_EVIDENCE/night26/`(X*/M*_1,2.png+`crops/`3x+`logs/`)。*per-region数値statsはPSスクリプトのLockBitsバグで未採番(視覚+ログが主)→READMEに明記*。
- 回帰(R1 default/R2 nm/R3 nm+pbr/R4 nm+pbr+nonormal/R5 nm+pbr+sk+fx/R6 全flag(+input=native/timer)+scene-cycle=20)=**全combo Responding生存**。InGame(scene-cycle路)=R3b/R4b first pass+texNormal=3+err0。R6終端**`live=0 slots=5 free=5`**均衡。R6 **60s WS=629/624/625MB平坦=リーク無し**。ビルドDebug/Release 0エラー(警告3=既存`RenderProbe`)。
- Game.ini(gizmo隠し`GUIEditor/ShowGrid/ShowFPS=False`)=**復元済git diff clean**。*教訓: 復元をASCII再エンコードした所Shift-JISコメントが文字化け→`git checkout`で修復。以後ini編集はバイト-safe必須。*
### 厳守(今回)
- commit/push/branch無し、二重device/swapchain無し、E3再調査無し、ゲームロジック/衝突/アニメ/アセット変更無し(タンジェント生成=loaderのみ)、**全nativeフラグ既定不变**(nm/pbr/sk/eff/input/timer既定OFF)、テスト緩和無し、新E工程番号無し(E4系列内E4-H)。詳細=PLAN E4-H。

## 2026-12-11 (night25) — Stage4 E4: **Ambient値スイープ(検証のみ・既定不変)** — **検証のみ・コード変更無し・コミット無し**
- `--native-pbr-amb=` ∈ {0.35A/0.45B/0.55C/0.65D/0.70E/0.80F}×2ショット+Lambert基準L(Release、gizmo=Game.ini隠し、`--scene-cycle=1`)。Crystal領域teal mask: WHOLE/CRY meanLum・CRY sat・CRY white%: A=56.8/84.1/0.465/0.0 ・ B=62.7/95.8/0.461/0.0 ・ **C=75.2/108.9/0.452/0.0** ・ D=91.4/121.4/0.448/0.07 ・ E=94.7/129.7/0.443/0.06 ・ F=108.1/141.3/0.443/0.07。
- **第1候補=C(amb0.55)**: 明るさLambert(104)へ近似・teal彩度0.452保持・white%=0・肉眼髭色滲み無し(0.80の過明を回避)。**第2=D(0.65)**。F(0.80)は過明・灰化。※CRY_stdはmask裁剪アーティファクトで平坦度判定不可(README)。
- **既定0.35のまま(既定値変更無し=候補記録のみ)**。採用可否=要ユーザー判断。証跡=`E4_EVIDENCE/night25/`(L/A~F_1..2.png+logs+README.txt)。コード/ビルド/既定変更無し。commit/push無し。

## 2026-12-11 (night24) — Stage4 E4: **PBR暗さ原因確定(passthrough確認+sensitivity)** — **調査のみ・コード変更無し・コミット無し**
- **経路全確認**: native HDR(`texture_hdr_` R16G16B16A16)→backbuffer(R8G8B8A8)blit=**`ps_tonemapping.fx` passthrough(ACES/gamma両コメントアウト:28/31)**=Lambert/PBR共通=**差分ではない**。probeのReinhard+gamma(RenderProbe.cpp:1366-68)はprobe専用。
- **Sensitivity(Release・`--native-pbr-*`CLI・center mean)**: L=102.8 / P0(amb.35 light4)=51.0 / P8(**light×2**)=**52.4(+1.4のみ)** / PA(**amb=0.70**)=**91.1(Lambertへ近似)** / P8A=91.1(light効果=0)。
- 結論=**暗さの主因=ambient定数項(`baseCol*0.35`)**でありlight irradianceではない。Lambertのfloor(`0.32+0.60*NdL`)+広い白rimが`/PI`暗化をマスク(=PBRに白rim欠落→彩度のみ高い)。方針A(シェーダ再設計)/B(gamma/ACES追加=エンジン全体影響=E3/E6凍結領域)/C(amb調整=PBRのみ候補→night25)。**normal mapは「局部的凹凸=髭色ではない」と明記**。証跡=`E4_EVIDENCE/night24/`(sens_L/P0/P8/PA/P8A.png+README.txt)。commit/push無し。

## 2026-12-11 (night23) — Stage4 E4: **Crystal クリアショットA/B(Lambert vs PBR・gizmo隠し)** — **撮影・調査のみ・コード変更無し・コミット無し**
- **撮影手順として確立(以後再利用)**: ①**SendInput系key injection(F5/SPACE)はエンジン不達(DxLibがDirectInput状態読取)**→`--scene-cycle=1`(既存・非ゲームdev probe)でInGame。②**Game.ini `[System] GUIEditor/ShowGrid/ShowFPS=False`**でwire gizmo/grid/frustum/FPS overlay隠し(検証=`Zref_gizmo_ON_overlay.png`/`Zref_gizmo_OFF_via_ini.png`、撮影後復元+git diff確認)。③トップダウンカメラはプレイヤー追従で見掛上毎ラン漂移→**同一セッション内ペアの相対比較**(ピクセル厳密A/B不可を明記)。
- **結果(center 1280x720・同位相4shot)**: meanLum **L(Lambert)=102.9/102.3/101.9/102.4 vs P(PBR)=51.7/50.4/51.0/50.2(≈半分)** / sat **L .063~.068 vs P .088~.098**=PBRは暗く・コントラスト高・彩度僅高。Crystal/Player/WoodenCrateは両設定で登録同一(結晶handle4/5)⇒差分はPSのみ。証跡=`E4_EVIDENCE/night23/`(README.txtに全対応表)。
- 示唆=night24(原因sensitivity)→night25(amb sweep)へ。コード/ビルド/既定変更無し。commit/push無し。

## 2026-12-11 (night22) — Stage4 E4: **全体回帰テスト(night20後基線確立)** — **実行のみ・コード/既定値不変・コミット無し**
### 目的
- E4-F/E4-G実装後の現状態を**統一基線**として記録し、以後のCrystal PBR品質改善前に**回帰の有無を判定**可能にする。実装変更はしない。
### 1) ビルド
- Debug 警告0/エラー0。Release 警告3/エラー0(全て`RenderProbe.cpp`既存: C4476@604, C4189 cA/cB 未参照)。E4変更TU(NativeModelRegistry/GameRender/NativeTextureCache)強制再コンパイルでも**新規警告0**。
### 2) フラグ組合せ回帰(10組合せ×Debug/Release)
- 1 default / 2 nm / 3 nm+pbr / 4 sk / 5 nm+sk / 6 nm+sk+pbr / 7 nm+effects+autofire / 8 nm+pbr+effects / 9 nm+sk+pbr+timer / 10 nm+sk+pbr+input=native。
- **全combo両ビルドで生存・Responding・クラッシュ0**。nativeサブシステムが期待通りon/off(既定OFF=1 defaultで全native log absent確認)。WS Debug 280〜614MB/Release 180〜517MB安定。
- ログ内"err"は全て誤検知/想定(旧.mv1/.xのFBX無しskip経路+パス語"T**err**ain"一致)。実エラー0、各native passは`first pass entries=13..17 cam=1 rt=1 dsv=1`正常到達。
### 3) 描画(Release=実画面)
- `Release_03_nm_pbr`: InGame表示(HUD "PBR:on")・Crystal/WoodenCrate/Player表示・黒/白飛び/欠落なし。`Release_02_nm`: "PBR:off"(Lambert)同一シーンを描画=両経路差(一部物体のフラット白 vs シェード/半透明)記録。コライダgizmoが多く微細陰影は判別困難(清視A/Bはtmpショット喪失で今回未撮影)。
### 4) Lifetime
- nm+pbr InGame **60s WS=180.4MB/Private=352.9MB 完全フラット**・応答維持=リーク/ハング0。nm+sk `--scene-cycle=20` 約55s=7サイクル clean Title↔InGame, e4e_scene.log live=0(InGame)/live=5(Title)安定, left単調, 非クラッシュ。
### 5) probe再確認(過去値と同値)
- pbr`specRatio=2.774306 highlightOK=YES` / skin`SKIN_PROBE PASS coverageDiff=0` / loop`frames300 DX11_LIVE PASS` / coexist 12s Responding 非クラッシュ。
### 6) 未検証(推測PASSしない)
- **GameOver→Title native経路=未検証**(--scene-cycleはTitle↔InGameのみ、GameOver devフック追加禁止)。Moon画面内実表示=本フレーミング外(登録のみ)。Crystal rough/metalマップ=FBX未同梱→scalar substitute(rough=.350/metal=0)。
### 厳守(今回)
- コード/アセット変更なし・Nativeフラグ既定不変・E4完了条件不変・E6案A不変・E3凍結維持・新E工程番号なし・GameOver devフック追加なし・git commit/pushなし。証跡=`E4_EVIDENCE/night22/`(README.txtに全対応表)。

## 2026-12-11 (night21) — Stage4 E7: **DxLib残置方針の整理・文書化のみ**(案A前提・実装なし・コミット無し)
### 目的
- E7のうち**安全な整理・文書化のみ**を実施。案A(night15採用=DxLibによるWindow/HWND/Device/Context/SwapChain/BackBuffer/Present維持)を前提に、DxLibを意図的に残す機能と残置理由、今後のNative化対象外範囲、Sampleシーンの扱いを記録。**E7=DxLib完全撤去工程に変更していない。残置設計判断も変更していない。**
### 1) DxLib残置方針の明文化(表で記録・既存判断不変)
- Window/HWND/メッセージループ/Device/Context/SwapChain/BackBuffer/`ScreenFlip`：**恒久残置(案A)**。`DxLib_Init`=device供給者(二重device不許可)、HWND=imgui/Input/MessageBoxの所有主。E6(案C)は碰撞Jolt/render parity/E3黒等が前提未解決で**保留**。
- MV1衝突判定/Raycast(`MV1CollCheck_Line/Capsule`/`CollResultPolyDimTerminate`/`ComponentCollision*.cpp`/`Scene.cpp:1644`/`SetWireFrame`)：**残置(案a)**。衝突=ゲームロジック本体・変更しない。Jolt無ヒット(§9-1)未解決。E4案aで独立実証済。
- `Model.cpp`MV1由来モデル生成基盤：**残置(案A)**。native`TryRegister`もfit/AABB元としてMV1 handle消費。純FBXは静的のみE4-F対応済。
- DxLib`animation_`アニメ論理：**残置(ロジック源維持)**。nativeは描画/再生ミラーのみ(night10b方針)。
- `ComponentTransform`ノードAPI：**残置(エディタgizmo依存)**。本編描画非依存。
- MV1描画側テクスチャ/描画状態(`SetUseTextureToShader(11)`等)・色定数`GetColor(87)`：**残置・低優先(E7掃除候補)**。**今回対象外**。
- `RenderVertex()`/`RefreshDxLibDirect3DSetting()`：**恒久維持・削除しない**(§8ブリッジ)。
### 2) Sampleシーンの扱い(実測)
- **一覧**: `src/Sample/`(SceneSample/SceneTest*/SceneShader/ScenePhysics*/SceneInput*/SceneAnimation*/SceneCharacter/SceneFps/SceneEmpty/SceneWater他)＋`src/Sample/Tutorial/`(01..13)＋`src/Sample/GameSample/Scenes/{Title,Over,Game}Scene`。
- **ビルド**: vcxprojに`src\Sample\...`を含む(計85箇所)→コンパイル・TypeInfo名前ツリーに登録(名前で解決/エディタ選択可)。
- **ゲーム本編参照=無し**: 起動=`data/Game.ini [Scene] Start="PoyPoy_Title"`。本編遷移`PoyPoy_Title→InGame→PoyPoy_GameOver→PoyPoy_Title`は全て`src/Game`(`PoyPoy_Title.cpp:42`/`PoyPoy_GameOver.cpp:42`)。`GetScene<>`照合でもSampleはSample同士参照のみ。
- **唯一の機関参照**: `SystemMain.cpp:338`=Game.ini Start解決失敗時フォールバック`CreateInstanceFromName("SceneSample")`→削除不可の根拠。
- **判断=デモ・検証用途/ゲーム本編移行対象外**。凍結/削除の実施は**要ユーザー判断**(削除しない)。観察(要確認・非Sample):`src/Game/test.cpp`(vcxproj:515)に`PoyPoy_Title`重複宣言。
### 3) E7 完了項目 / 未完了項目
- 完了(今回)：残置DxLib最終方針の明文化(案Aで既決)/Sample扱いの調査・根拠化/この記録。
- 未完了・今回外(指示)：`Precompile.h`include/色定数整理(87所)/Sampleの実際の凍結・削除実行(要ユーザー判断)/残置DxLibコード削減自体(案A＋render parity/E6前提)。
### 厳守(今回)
- コード変更なし・ビルド/実行テストなし・`Precompile.h`include/色定数整理なし・DxLib API/Sample削除なし・Nativeフラグ既定不変・E4完了条件/品質判定不変・E6案A不変・E3凍結維持・NativeEffects正式編入なし・新E工程番号なし・git commit/pushなし。詳細=PLAN E7実施結果 night21。

## 2026-12-11 (night20) — Stage4 E4 Phase2: **Crystal native PBR(`--pbr-probe`のGGXをnative描画へ移植、`--native-pbr`既定OFF)** — **実装・実画面検証済(Debug/Release・コミット無し)**
### 目的
- 既存`--pbr-probe`(Cook-Torrance GGX+Smith+Schlick)のBRDFを**実native静的描画**へ移植しCrystal品質改善。既存Lambert`DrawMaterial`経路は**比較・ロールバック可能**なまま保持。probeの"fixed"値(fake dome normal/固定eyePos/Reinhard+gamma tonemap/coin固定lightDir)はgame側へ搬入しない。
### 実装(3ファイル・`--native-models`既定OFF不変)
- `src/System/Graphics/GameRender.{h,cpp}`: PBR PS variant `m_psPbr`+CB `CBDataPbr`(material=(rough,metal,ambient,lightI))追加。共有`kVsCode`(world`nrm`/`wpos`/`uv`)と既存mesh VBを再利用。`DrawPbr(...)`新設。GGX/Smith/Schlickはprobeから移植しつつ**fake dome normal/固定V/Reinhard+gammaは不搬入**→実world normal+実camera eyePos、出力は**linear HDR**(`c=(diffuse/PI+spec)*NdotL*lightI + baseCol*ambient + emissive`, caller既存blitがtonemap、HDR RT/exposure不変)。
- `src/System/Graphics/NativeTextureCache.{h,cpp}`: `MaterialTextures`にroughness/metalness map key/srv+各**SCALAR factor**(hasRoughnessFactor/roughnessFactor/…)追加。`LoadFromMaterial`で`aiTextureType_DIFFUSE_ROUGHNESS`(=16)/`aiTextureType_METALNESS`(=15)+`AI_MATKEY_ROUGHNESS_FACTOR`/`AI_MATKEY_METALLIC_FACTOR`読込(本assimp 5.x、`aiTextureType_ROUGHNESS`は**非存在**)。factor無時は呼び出し側既定(assimp暗黙値不採用)。
- `src/System/Graphics/NativeModelRegistry.cpp`: `--native-pbr`(**`--native-models`併用必須**=既定OFF保持)追加。`MatData`にroughTex/metalTex/rough/metal。`loadMatData`でscalar解決=**CLI > FBX factor > default**。`DrawPass`は`usePbr`でopaque/transparent両列を`DrawPbr`へ切替(eyePos=`cam->GetPosition()`)、Lambert`DrawMaterial`は残置。knob=`--native-pbr-rough=0.35 / -metal=0.0 / -amb=0.35 / -light=4.0`(検証値)。
### `specRatio 2.77`の位置づけ(今回確定)
- probe readbackの`maxLum/avgLum`(coin quad+fake dome normal+固定光+自前Reinhard/gamma)。shader定数ではなく**"GGXが局所ハイライトを生成=flatでない"の検証指標**。night20でprobe再実行→**`specRatio=2.774306`/`highlightOK=YES`**(probe経路は無変更・不変確認)。
### Crystal状況(捏造無し)
- `Crystal_1`はalbedo+emissive+normalのみ、**rough/metal map無し**→dielectric scalar(rough=0.35,metal=0.0)fallback、logに`texRough=''->0 texMetal=''->0`。normal mapはprobe BRDF非使用=今回の範囲外。
### 検証(Debug/Releaseビルド**0エラー**・Release実画面、SPACE起動=Releaseにはdebug scene-combo popup無し)
- **A/B目視**(`.tmp/kilo/shots/e4p2c_lambert/e4p1_lamb_7.png`=Lambert vs `e4p2f_pbrdefault/e4p1_pbr_5.png`=PBR既定): InGame水晶場で**いずれも茶crate/白moon/teal crystal/grey床で視認性一致**。PBRはGGX energy-conservation+specularを付加(緑wireframe=Physics collider gizmoでLambert/PBR双方に存在=非PBR artifact)。
- **Calibration所見(重要)**: probeのlightColor+Reinhard tonemapを意図非搬入した為、初期ambient0.15ではcrate/moon等diffuse物体が**Lambert比大幅に暗化**(旧Lambertの0.32 floorが物理的に暗い`/PI`diffuseをマスクしていた)。→light irradianceはprobe固定値ではなく**正当なPBRパラメータ**として`--native-pbr-light`を追加、`amb=0.35/light=4.0`を視認性検証済みの既定に(旧Lambert readability整合)。より物理寄り=`--native-pbr-amb=0.15`で暗/高コントラスト化可。
- **回帰(同一run)**: Crystal/SmallCrystal `reg ... fitS=(1.0000,1.0000,1.0000)`、moon/crate/halo/**Player(skinned)**のInGame描画確認(skinnedは`SkinnedRenderer`独立経路=本変更非対象)、`first pass entries=17 cam=1 rt=1 dsv=1 1280x720`、`error/fail`無。
### 既定回帰(重要)
- **無flag起動**: ALIVE・**`e4_native_models.log`生成無し**=変更は`--native-models`無しで完全不活化。`--native-models`(単独)=従来Lambert(path不変)=比較/ロールバック可。
### 既知/残課題(正直記録)
- **Crystalの視覚改善は控えめ**: (a)rough/metal map無し(dielectric scalar)、(b)Crystalはemissive支配、(c)単一方向光+視座依存specularの可視域が狭い=劇的変換には未達。実assetのrough/metal map導入で真価発揮(機構は実装済)。
- 既定amb0.35/light4.0は**Lambert視認性に寄せたcalibration**(厳密なIBLは未実装、ambientはflat fill近似)。shadow/contact shadowは今回の範囲外(未実施)。
- skinnedは無変更(GameRenderの静的PS variant追加のみ、skinned shader非変更)。

## 2026-12-11 (night19) — Stage4 E4-F: **FBX-first static loader**(純FBX=WoodenCrateをnative描画、`--native-models`既定OFF) — **実装・実画面検証済(Debug/Release・コミット無し)**
### 目的(night15棚卸しの残課題を解消)
- night15調査(`PLAN:350/363`)が「**純FBXのみ(WoodenCrate)=MV1 handleをfit元に消費する`TryRegister`を通せずnative経路にも入れない=FBX-first loader要**」と記録、かつ「ランタイム目視は未再検証」だった。本タスクで**静的FBX(WoodenCrate)をMV1無しでnative描画**する。
### 実装(3ファイル・`--native-models`既定OFF=不変)
- `src/System/Graphics/NativeModelRegistry.{h,cpp}`: `TryRegisterFbxOnly(model_path)`新設。`.fbx` sibling導出→`GameRender::LoadMesh`→`loadMatData`→**fit=IDENTITY**(MV1不存在=AABB校正元が無く、FBXのノードツリー変換済み頂点がそのままエンジン空間=静的pathがMV1-fitで約1.0だった事実と同じ根拠)。**サイズはコンポーネントのworld行列(=`SetScaleAxisXYZ(10)`が`model_transform_`→`GetWorldMatrix()`に焼付)が担う**。既存`TryRegister`/`Add`/`DrawPass`のgateは無変更。
- `src/System/Component/ComponentModel.cpp`: **`Load`**の`.mv1不在`分岐で`animations_desc_`空なら`TryRegisterFbxOnly(path_)`を試みhandle取得(成功時は`ErrorFileNotFound`を立てず=描画可能扱い)。**`Draw`**の`native_mesh_!=0 && 非アニメ`チェックを`!Initialized`ゲート**前**へ移動→MV1未ロード(Initialized=false)でもnativeキューへ。MV1 native path(Initialized=true)は挙動同一。
### skinned FBX-firstは**意図的に未実施(検証不能のため)**
- `NativeSkinnedRegistry::TryRegister`は`mv1_handle>0`+`mv1AABB()`で**骨空間キャリブレーション(`cal`)**を算出(FBX Z-up→MV1 Y-up+scale)。`mv1AABB`取得成功が必須。かつ**MV1を持たないskinnedアセットは実在しない**=FBX-only skinnedを描画・検証できる対象が無い。盲目実装は既存skinned回帰リスクのみで検証不能→追加せず既存skinnedはMV1経路維持(night19の指示「実測不能をPASS化しない」遵守)。WoodenCrateは静的なので本件は非該当。
### 検証(Debug/Releaseビルド**0エラー0警告**・実実行実測)
- **`--native-models --scene-cycle=20`**(Title↔InGame自動往復でSpawner→crate生成を確実化。手動SPACEはdebug scene-comboが横取りするため不採用):
  - `e4_native_models.log`: **`reg-fbxonly data/Game/Models/Items/WoodenCrate.mv1 handle=3 box=(-0.400,-0.000,-0.400)-(0.400,0.800,0.400) fit=IDENTITY`**(raw 0.8m立方・XZ中心・base y=0、×10で8単位=コリジョン半径4と整合)+ **`mat .../WoodenCrate.fbx handle=3 name='Crate_WoodTex' ... texBase='Crate_wood.png'->1`**(**実アセットのテクスチャ**をロード=捏造無し)+ **`first pass entries=16 cam=1 rt=1 dsv=1 1280x720`**(crate=handle3をHDR RT+depthへ描画提出)。
  - **目視(`.tmp/kilo/shots/e4p1_final/e4p1_dbg_cyc_14.png`)**: InGame窓に**木目テクスチャの木箱が複数**(結晶のteal diamondと明確に区別)描画=FBX-first描画を**画面上で確認**。
- **回帰(同一run)**: moon/Crystal/SmallCrystalは引き続き`reg ... fitS=(1.0,1.0,1.0)`(既存native path無変更)、Cube.x/Ring.x/Stage00.mv1はfbx sibling無しで`skip`→DxLib fallback維持。
### 既定回帰(重要)
- **無flag起動(`--scene-cycle=8`)約46s**: ALIVE・**`e4_native_models.log`生成無し**=`TryRegisterFbxOnly`/`Load`/`Draw`変更は`--native-models`無しで完全に不活化(既存DxLib/描画挙動不変)。
### 既知/残課題(正直記録)
- **material#0のみ適用**: crateの`.mtl`は`Crate_Brace/Frame/WoodTex`の**3マテリアル**だがnative pathは`loadMatData`=material#0のみ読込(E4-B-B由来の1material制約)→現状`Crate_wood`相当が描画、brace/frame纹理は単一マテリアル制約で非適用(機構上の残課題・静的geometry可視は達成)。
- `PoyPoy_Crate.cpp:45`の`SetDiffuse("WoodenCrate_basecolor.png")`はpng実体不在(DxLib pathのみの参照)。native pathはFBX内materialを使うため非影響。
- Default ON化条件②は「fbx健全+FBX-first loader実装済・目視確認済」へ進展。**結晶shading③**は引き続き残(night11方針未判断)。

## 2026-12-10 (night18) — 工程e1.3: 実gameイベントハンドラ直呼び出し検証(`--e13-test`＝実`Bomb::Explode()`) — **実画面検証済(Debug/Release・既定OFF・コミット無し)**
### 実装(1ファイル・dev限定・通常ロジック不変)
- `src/Game/InGame.cpp` の`InGame::Update()`にdevフック追加。既定OFF(`--e13-test`)。押下は`Input::IsKeyDown(KEY_INPUT_B)`(エッジ判定)+30フレーム(~0.5s)クールダウンで**連射/多重発火を防止**。
- Bで`Scene::Object::Create<PoyPoy::Bomb>()`をSpawn→**実`Bomb::Explode()`(PoyPoy_Bomb.h:42・public)を直呼び**。→内部で`Blast::Spawn`(近接Damage/ノックバック/誘爆)+`ComponentEffect::Object::Create("hanabi.efkefc")`(PoyPoy_Bomb.cpp:113-117)→`ComponentEffect::Play`→`NativeEffects`。e1.2の`Create直呼び`ではなく**実gameイベントハンドラ経由**である点が本検証の主眼。
- devログ独立ファイル`e13_bomb.log`(append, NativeEffects側`e1_native_effects.log`とは別handleで競合回避)に発火1行を記録。
- 既存の`--e12-test`/`--e12-spam`/`--native-effects`（既定OFF）は**一切変更なし**。
### 配置=`カメラ前方`の実ベクトルは取れず**固定トップダウン視軸**で代替(正直記録)
- 当初は`ComponentCamera::GetCurrentCamera()`の`GetViewMatrix()`/`GetPosition()`から前方+上へ配置を試み、**DIAGログで`ep=(0,0,0) fwd=(0,0,0)`(owner名は正しく`Camera`)を実測**。本ゲームのカメラは`ComponentCameraTopDown`(PoyPoy_Camera.cpp:26)が毎フレーム自前でビューを組み立ててグローバル/`DebugDraw3D::SetViewProj`へプッシュする経路で、`ComponentCamera`の`mat_view_`/`position_`はscene-Update時点では未算出(=ゼロ)。`DebugDraw3D.h`にgetter公開なし、TopDown側にもeye/targetのgetterなし(`GetHeight()`のみ)。よってscene-Update位相で前方ベクトルを安全に得る方法がない。
- 本シーンカメラは**固定**(follow_weight=0, 注視中心(0,0,55) PoyPoy_Camera.cpp:27)なので、Bombを**その視軸上=注視中心の直上`(0,25,55)`**に配置。画面上中央に確実に載り、かつ地面キャラ(Player/NPC 80HP)を爆風半径45外に外す(=実Damageが通常キャラに乗らない)。これは**liveカメラ前方ベクトルの算出ではない**dev配置である点を明示。
### 検証(B=1回押下, `e13_shot.ps1`, スクショ`.tmp/kilo/shots/e13_final/e13_{dbg,rel}_{base,0..9}.png`)
- **Debug**: base=効果なし→B直後frame0に`Blast`のWireSphere(オレンジ,半径45)+hanabi加算glowが画面中央に巨大表示(frame0)→frame3(≈0.27s)でblast球消失・hanabi粒子は暖色小クラスタに**減衰**。`e13_bomb.log`=「B -> spawn Bomb@(0,25,55) -> Bomb::Explode()」。全キャラ80/80(意図的に爆風外)。
- **Release**: base=該当位置に効果なし→frame0にhanabiの白熱puff出現(Releaseは`DebugDraw`のWireSphere非表示のためblast球は不出、**hanabi粒子のみ**)→frame4(≈0.36s)で暖色glowに**減衰**。baseとの差分で粒子であること立証。
- 両ビルドで**実`Explode()`→NativeEffects到達+可視化+減衰**を確認。e1.2と異なりtriggerは実gameハンドラ(`Bomb::Explode`)。
### 既定回帰(重要)
- **無flag起動25s**: ALIVE・Responding=True・`e13_bomb.log`**生成なし**=e1.3フックは既定で完全に不活化。`--native-effects`既定OFFも不変(NativeEffects触っていない)。
### 判定=**BombのみPASS**／木箱・被弾は意図的に未実装(下記)
### 未実装(安全上の理由・`Crate::Break`/`ComponentKnockback::OnKnockHit`)
- **`Crate::Break`(PoyPoy_Crate.h:33=`protected`)**は外部から直呼び不可。唯一の実経路はcrate自身の`contact_func_`(PoyPoy_Crate.cpp:66-73)で、それも`ComponentThrowable::OnContact`(public)内かつ**`IsArmed()`真**(armedは`Throw()`のみで付与)で発火。devから安全に呼ぶにはcrateをSpawn→`Throw()`(ゲーム状態を書き換える)→合成`HitInfo`を`OnContact`に与える必要だが、Break内で`Scene::Object::Release(SharedThis())`が**OnContact実行中に走る=オブジェクト寿命リスク**。既存ロジック改変( friend/公開devアクセス追加)を要するため、指示に従い**無理に実装せず報告**。
- **`ComponentKnockback::OnKnockHit`(public)**は`hit_collision_`が**THROWABLEグループでarmed・水平速度>0.01・非爆発**の実投げ物を要求(ComponentKnockback.cpp:103-133)。合成HitInfoを渡すには実RockをSpawn+Throwしてlive collision参照を組み立てる必要があり、内部で対象Characterへ`ApplyDamage`(死亡→除去が呼出中に走る可能性)を適用。**ゲーム状態を書き換え crash/lifetimeリスク**。よって未実装。
- どちらも「既存衝突/ダメージ/投げ物ロジックの改変」または「live game状態の合成改変」を要する=本工程の安全制約(ロジック不変)と両立せず。実プレイの投擲→着弾による実Break/実被弾発火は今回のdev hookでは再現していない(未検証事項)。
### 次の拡張
- 実プレイ操作(PickUp→Throw→着弾)によるcrate実Break/knockback実被弾の回帰確認(操作自動化が必要)。または承認済みdevアクセス追加で実Break直呼び。

## 2026-12-10 (night17) — 工程e1.2: 実ゲームイベント発火のComponentEffect経由検証(`--e12-test`) — **実画面検証済(Debug/Release・コミット無し)**
### 調査(コードread-only・事実は全てfile:line)
- **爆弾**: `Bomb::Explode`(PoyPoy_Bomb.cpp:117)→`ComponentEffect::Object::Create("hanabi.efkefc")`→`EffectObject::Create`→`ComponentEffect::Construct(owner,path)`→`Load(path)`(native分岐で`LoadPreset`→handle)→`obj->Play()`→`ComponentEffect::Play`native分岐→`NativeEffects::Play`→`ParticleManager::Play`。
- **木箱**: `Crate::Break`(PoyPoy_Crate.cpp:103)が同じ`Create("hanabi.efkefc")`。crateはInGame生成あり(InGame.cpp:52,Spawnerプーリング PoyPoy_Spawner.cpp:30)。ただし**WoodenCrate.mv1不在でcrateモデルは非描画**(夜16既知)。Breakは衝突(armed投げ物接触, :66-73)で成立しうる=破壊イベント自体は成立、ただし実プレイ発火は今回強制できず(下記)。
- **被弾**: `ComponentKnockback.cpp:155-164`が`hit.efkefc`(hit_effect_path_, h:102)を**non-爆弾投げ物の直撃**時に当地点で`Create`。
- **EffectObject自己解放→Stopがburstを止めないか=NO(問題なし)**: `AddEmitter`(Particle.cpp:109)が`initialBurst`を即プール生成、`KillEmitter`(:124)は`e.alive=false`のみで**生成済み粒子は消さない**。EffectObjectは1フレーム後release→`Exit`→`Stop`→`KillEmitter`だが、burst粒子は各自lifetime分減衰し最後まで描画。`DrawPass`はシーン切替時`Scene::GetCurrentScene()`ポインタ差で`pm.Reset()`(NativeEffects.cpp:204-209)。
### devテスト手段(NativeEffects.cpp・既定OFF・通常ロジック分離)
- `--e12-test[=hanabi|=hit]`: 実gameと同じ**`ComponentEffect::Object::Create(...)`**を呼び出す(**ParticleManager::Play直呼びではない**)。カメラ前方+上に1.6s毎に発火。`--e12-spam`=0.08s毎(負荷用)。いずれも既定OFF・dev限定。
### 検証(スクショは`.tmp/kilo/shots/e12_final/{dbg_hanabi,dbg_hit,dbg_hit_fade,rel_hanabi,rel_hit}.png`)
- **Debug**: hanabi=白熱コア+暖色縁の巨大burst目視(64fps・HUD/モデル/カプセル無傷)。hit=巨大シアン系光球目視。hit**減衰**=ピークframe→後frameでほぼ完全消失(粒子残留なし)。
- **Release**: hanabi=白熱コア+暖色縁burst(196fps)。hit=巨大シアン系光球burst。両方目視確認。
- `e1_native_effects.log`に`e12 fire hanabi`/`e12 fire hit`記録、`first draw active=220`(hanabi)。
### 負荷・安定性(実イベント経路=ComponentEffect)
- Debug rapid spam 24s: WS 698→605MBで**平坦**、Responding=True、クラッシュ無、粒子プール上限(4096)でバウンド。
- Debug `--e12-spam --scene-cycle=10` 27s: WS 601.8MB**平坦**、10切替で毎回`live=0`/`cycle done live=0`(残留蓄積なし)。
- Release `--e12-spam --scene-cycle=10` 30s: WS 511.7→503MBで**平坦**、Responding=True、`cycle done live=0`。
### 判定=**PARTIAL(後述の理由)**／次の拡張
- ハードコードpreset近似(`.efkefc`精密再現なし)。`--e12-test`/`--e12-spam`はdev scaffold(本番撤去要検討)。木箱は**モデル非表示のうえ実Break発火は今回スクリプト不能**(headless操作不安定)。実bomb/knockbackも同様に実trigger強制できず、検証は同一経路のdev発火による。

## 2026-12-10 (night16) — 工程e1: ネイティブパーティクル効果の本番描画(`--native-effects`、**既定OFF**) — **実装・Debug/Releaseビルド・検証済(コミット無し)**
### 実装(案e1・Effekseer再接続なし/.efkパースなし/既存エフェクト資産読込なし)
- 新規 `src/System/Graphics/NativeEffects.{h,cpp}`：本番フローbridge(`Init/Update/DrawPass/Reset/Shutdown/LoadPreset/Play`)。`--native-effects`でのみ有効。dev確認用の`--e1-autofire`(非既定・非ゲームロジック)追加。
- `Particle.h/.cpp`：`ParticleConfig`に`initialBurst`/`emitDuration`(0=旧来互換)、`Emitter.elapsed`。`AddEmitter`でburst即時生成、`Update`で`emitDuration`到達時auto-kill。
- `ParticleManager.h/.cpp`：`NativePresetFor`/`LoadNative`/`Reset`追加。本番で`Enable(GetD3DDevice)`。burst preset=Explosion 220/dur0.35/warm・Hit 90/dur0.18/cyan・Spark 45/dur0.12・else 40/dur0.25。`ConfigFor`(probe連続)は維持=既存probe回帰なし。
- `ComponentEffect.cpp`：native `Load`/`Play`分岐。`Play`は`GetOwner()->GetMatrix()`分解のワールド座標でburst一発生成(EffectObjectのframe-1自己解放に非依存)。
- `SystemMain.cpp`：`Init`(shader後)・`Update`(delta後)・`DrawPass`(HDR、`DebugDraw3D::Flush`後・tonemap blit前)・`Shutdown`(Scene::Exit後)接続。E0共存規約=`RenderVertex()`→`OMSetRenderTargets`(HDR RT)+viewport→`pm.Render(view*proj,camRight,camUp)`→`RefreshDxLibDirect3DSetting()`。`ActiveCount==0`で即return(無効時no-op)。
### 検証
- **Debug**：`--native-effects --e1-autofire`→`Init enableOK=1`/`first draw active=220 rt/dsv有効 1280x720`。スクショで中央白い加算burst→次フレーム暖色spriteへ拡散・減衰を**目視確認**(カメラ整合・HUD/モデル/グリッド無傷)。`--native-effects`単体=無triggerで無描画・安定。Title=無particle・無クラッシュ。
- **メモリ**：in-game autofire約24s WS271.7→272.0MB(平坦=leakなし)。`--scene-cycle=8 --native-effects --e1-autofire`約36s WS609→602MB(平坦)・skinned ActiveCount 5↔0往復/`cycle done live=0`、Responding持続=シーン遷移のReset+パーティクル上限保持。
- **Release**：ビルド**0エラー**(警告3件=`RenderProbe.cpp`既存)。`first draw active=220`で描画経路実行を立証(短burstでスクショは取り逃し)。
### 既知問題/限界
- ハードコードpreset近似(`.efkefc`精密再現なし)。色はHDR加算→tonemap後clampで白飛びコア(仕様許容)。実際のgame trigger(bomb/crate/knockback)は決定論的に強制できておらず、目視確認はdev`--e1-autofire`経由。`resources/*.png`は引き続き未使用。`--e1-autofire`はdev scaffold(本番撤去 or 非既定維持)。
- 次の拡張=実際のtrigger回帰／テクスチャSRV載せ／案e2 native .efkパーサ／既定Enable方針判断。計画書「### 工程e1」に詳細。

## 2026-12-10 (night15) — Stage4 方針決定: **案A正式採用(DxLib Window/SwapChain/Present維持)** + native化残存の棚卸し — **方針変更・棚卸し・調査のみ(実装/ビルド/コミット無し)**
### 方針
- **案A採用**: Window/HWND/メッセージループ/Device/Context/SwapChain/BackBuffer/Present(`ScreenFlip`)/既存互換=**DxLib託送を維持**。DxLib完全撤去は当面の目標としない。E0共存構造維持。
- **E6扱い**: E6-A=**完了**／E6-B=本番窓接続せず**保留**／E6-C〜G=**実施しない**／HWND・SwapChain・Present自前化=**保留**。未完了放置でなく案A採用で**当面の移行対象外**。計画書E6ヘッダ+「### 方針決定(night15)」に記録。
### MV1依存の残存(実測・削除しない)
- **衝突(意図的残置)**=ComponentCollision `MV1CollCheck_Line(7)/Capsule(6)`+Scene.cpp:1644+CollisionBox(Cube.x debug)。案Aで維持。
- **モデル生成基盤=native描画もMV1経由**: `Model.cpp`(MV1Get*)が頂点/マテリアル構築、`NativeModelRegistry/NativeSkinnedRegistry::TryRegister(path,*model_)`も**MV1読込成功後のMV1をAABB/fit元**に消費→**純FBXのみ(WoodenCrate/Halo)はnative経路にも入れない**(FBX-first loader要)。
- **アニメ論理**: `Animation.cpp:517/533` MV1LoadModel、DxLib `animation_`=ロジック源(night10b)。
### モデル移行残作業
- skinned(Player1/NPC/Dummy)+static(moon/Crystal/SmallCrystal)=native実装済・既定はDxLib(段階採用=要承認)。
- **WoodenCrate=無表示**: `PoyPoy_Crate.cpp:25`がWoodenCrate.mv1を要求するが**実体は.fbx/mtl/blend+pngのみ(.mv1不在)**+`:45`のbasecolor.pngも不在→`ComponentModel::Load:80`のCheckFileExistence=false→ErrorFileNotFound→描画スキップ。対応=mv1用意 or FBX-first loader(代替アセット自作せず)。
- **HaloOuter/Inner=未統合**: .fbx+pngあるがゲーム参照ゼロ(probeのみ)。Ring.x=fbxなし・DxLib primitive残置。
- **Crystal/shading**: 白facetの主因=albedo×Lambert+rim(emissiveでない/night11)。native=簡易Lambertのみ→roughness/metal/PBR未。既定DxLib=品質OK、native既定化時のみ課題(`--pbr-probe` specRatio2.77基準)。
### Effekseer現状(調査のみ・削除/再接続しない)
- **実ライブラリはStage1で既に撤去済**(`Precompile.h:61-69`がEffekseerStub.h include)。`EffekseerStub.cpp`: Init/End/DeviceLostCallback/Sync3DSetting=no-op、Update/Draw=DxCoexistLayer、Load/Play/Set*/Delete/IsPlaying=**ParticleManager(native)**。ゲーム呼出=ComponentEffect/PoyPoy_Bomb:117/Crate:103(ComponentKnockback.h:102)。
- **資産実在**: Effect/にhanabi.efkefc/hit.efkefc/test.efkefc+.efk+resources/{core,star,ring}.png。
- **ParticleManager::Load(:45-61)は.efk/.efkefcをパースせず、パスキーワード→ハードコードpresetのみ**(実エフェクト定義は無視)。
- **重要(有効化の穴)**: `ParticleManager::Enable`は`DxCoexistLayer::Init(:289=`--dx11-coexist`)`とprobe(:1010/2394)**のみ**。既定ゲームフローはEnableせず`m_enabled=false`→Play/Update/Render=no-op。**→既定ビルドではゲームのエフェクトは表示しない**。現に描画はcoexistオーバーレイ/probeのみ。
- 再接続可能性=EffekseerForDXLib復帰は案Aと整合可だがnative HDR/presentと順序交差(E3類似)検証要。共存設計案=既存DxCoexistLayer規約でParticleManagerを本番ゲームカメラで描く(新規1〜2ファイル依存)。実装方針3案(e1 preset運用/e2 native .efkパーサ/e3 Effekseer再接続)を計画書に記録(実装しない)。
### 次(次指示待ち)
- 推奨実装順序=①エフェクト本番描画(案e1: 本番フローでEnable/Update/Render統合)②WoodenCrate決断+対応③Crystal shading強化④Halo統合⑤全体回帰。**工程A=e1**、完了条件=game窓でhanabi/hitがカメラ整合で描画+HDR/imgui順序不変+回帰全緑(既定ONなし)。

## 2026-12-10 (night14) — Stage4 E6事前調査・設計: Window/HWND/Present 自前化 — **調査のみ(コード/ビルド/コミット無し)**
### 方針
- 実装禁止の調査・設計タスクとしてE6(WINDOW/HWND/Present自前化)を全ソース読みで確定。設計=計画書「#### E6事前調査・設計(night14)」にPhase0〜5記載。
### 確定した事実(全箇所 file:function:line)
- **HWND/Device/Context/SwapChain/Present=全てDxLib所有**。HWNDは`DxLib_Init()`(WinMain:209)のみが生成、全表示設定はinit前DxLib呼出(146-207)。`GetMainWindowHandle()`参照先=ImGui.cpp:217/InputMouse.cpp:57/Scene.cpp:769/808/**818 DestroyWindow**/SystemMain.cpp:235/Shader.cpp:112/ComponentTransform.cpp:33-34。
- **native層はdevice/swapchain非所有**=`GetUseDirect3D11*`借用(Render/Texture/ImGui/DebugDraw3D/Tonemap/DxCoexistLayer/NativeModelRegistry/PoyPoy_UI/Model)。`RendererDX11.cpp:17-101`=自前device+factory+SwapChain+Presentの実装だが**probe専用・DxLibと同窓共存実績ゼロ**。
- **BB/RTV/DSV=RenderInit(257)でDxLib bb/DSを`shared_ptr<Texture>`ラップ、ComPtr AddRef、clear()はview Resetのみ=DxLibテクスチャ解放しない**。RenderExit(328)→DxLib_End(332)順序健全。
- **Present対象=DxLib swapchain backbuffer**。`SystemDraw`(526)=全部HDRへ描画→トーンマップHDR→DxLib bb(579/580)→`ScreenFlip()`(WinMain:315=DxLib present)。native層はゲームフローで一度もPresentしない。
- **リサイズ/DPI/ランタイムfullscreen=現状未対応(起動時固定のみ)**。device reset=Effekseer callback頼み。
- **ImGui=DxLib HWND+`SetHookWinProc`(WM_CLOSE→process_end)+DxLib device**接続。HWND/device取得替え+wndproc直結で切り離し容易。
### 設計結論(案A/B/C)
- **案A(現行)=推奨定着**: native描画(E0〜E5)+ウィンドウ/presentはDxLib託送。実装コスト0・回帰済。DxLib依存=device供給+presentに局所化済み。
- **案B(HWND自前+SwapChain共有)=不可**: DxLibは外部HWND受領API無し、同窓1SwapChain制約で破綻。
- **案C(全自前)=big-bang**: **同HWNDは1SwapChainのみ**=native present導入はDxLibのgraph/window役割撤去と同時でないと不可。前提=**碰撞Jolt(MV1ハンドル撤去)**+**full render parity(MV1/WoodenCrate/shading)**+async-load native化+2D imgui化+device-lossリサイズ対応。
- **重要**: device共有(E0)は可能だが**swapchain/present共有は設計上不可**。present自前化は段階導入不可・全DxLib描画撤去と同時。
### 工程分割(安全度)
- **今すぐ安全=E6-A(棚卸し・今回完了)+E6-B(RenderProbeで自前窓/swap/Present/リサイズ単独検証のみ)**。E6-D〜G(リサイズ/統合/HDR接続/DxLib撤去)は**碰撞/E3/render parity前提=現存ブロッカー直結→ユーザー判断無くして着手不可**。
### ユーザー判断が必要な事項(次)
1. 碰撞=JoltでMV1ハンドル撤去か案a残置か(案C成立条件)。
2. MV1描画=native完全実装かDxLib残置か(残置なら案C不可・案A定着)。
3. ランタイムリサイズ/DPI変更/fullscreen要否(E6-D驱动)。
4. 案A(ウィンドウ/present=DxLib託送)を最終着地として許容するか。

## 2026-12-10 (night13) — Stage4 E5-B: DxLib依存棚卸し + delta-time native化 — **実装・回帰PASS(既定ON化なし)**
### Phase1 DxLib API全体棚卸し(実測)
- 調査法=`DxLib.h`の`extern`宣言2424種×`src`(非Sample)を`rg -wF`突合=**154種**。頻度表=`E5_EVIDENCE/dxlib_api_usage_game.txt`。10分類表=計画書「E5-B前: DxLib API全体棚卸し」。要点: **Sound=0種/Effekseer=全stub(native)**、入力=E5-A済、**時間管理=E5-B本日**、モデル衝突系=案aで意図的DxLib残置、**ウィンドウ/flip/ProcessMessage=E6(最終)**、`RenderVertex`=§8ブリッジで削減対象外。
### E5-B 実装(時間管理のDxLib削減)
- `SystemMain.cpp`: `NativePerfMicroSec()`=QueryPerformanceCounter+周波数、`(c/f)*1e6+(c%f)*1e6/f`で64bit overflow回避+`UseNativeTimer()`(`--native-timer`既定OFF)。`GetPerformanceCounterMicroSec()`を分岐=**既定はDxLib `GetNowSysPerformanceCount`路維持(A/B比較可)**。既存`--native-*`既定OFF方針遵守。
### 検証(今回実行・事実)
- **数値等価**(一時delta-log probe→証跡`e5_timer_dx/qpc.log`): dx mean15.401ms(min14.485)/qpc mean15.361ms(min14.340)、frame1ヒッチ両側~85-92ms一致。
- **挙動等価**: all3+native-input+native-timerでwalk再生**blend=0.20s厳守**(`e5b_nattimer_*.png`)。
- **入力client座標パリティ**(一時probe→証跡`e5_mouse_probe.log`): native MousePoint==DxLib GetMousePoint @(100,200)/(640,360)/(1150,640)/(512,289)完全一致・btn 0x0==0x0。→ Phase4「カーソル位置/クライアント座標」=**ログ立証済**。Gamepad/スティック/トリガー/接続断=**実機要(PASS化せず)**。
- **回帰**: Debug/ReleaseビルドPASS(0 error)。Debug×{default/all3/native/nattimer/native+timer/uidx}+Release×{default/native+timer}=**全Responding**(`e5b_p6_*.png`)。probe=skin fade=1/loop DX11_LIVE frames300 fps199/coexist frame480 Responding。**lifetime(scene-cycle native-timer)=均衡(終端live=0 free=5)**※汚染ログ45/5はクリーン再実行で10/10に訂正。30s native-timer+input=全Responding。診断probe類は全除去(grep確認)。
### Default-ON(切り替え無し・指示)
- delta-time: 等価立証済だが**既定はDxLib維持**(段階採用は要承認)。native入力既定=dxlib維持(imgui=DxLib給fed非依存/mouse詳細・pad=実機)。native models/skinned既定OFF(WoodenCrate.mv1②/結晶shading③)。
### Phase3所見(単独安全な後続=尽きた)
- `GetNowCount`(WinMain srand seed)は挙動中立だがE6隣接=保留。残るDxLib削減は**E6(ウィンドウ/hwnd/present/async-load)**依存、または**CB native化/MV1描画状態掃除=限定的影響でなく専用タスク**、または**衝突ゲート(E4/Jolt)**=現E5-Bの安全連続実装領域は完了。次に進む段階=**E6(要hwnd自前化方針承認)**。


### P1 NativeSkinnedRegistry lifetime/所有権(実装)
- `NativeSkinnedRegistry.cpp`: `Instance{asset,ctl,gen}`+**free-list `g_freeSlots`**+**id=(gen<<16)|(slot+1)**、`lookup(id)`/公認`Release(id)`(冪等・stale/二重解放=no-op)/`ActiveCount()`、登録側はslot再利用時`gen++`→**stale idはlookup失敗**。全API(SetClip/Loop/Playing/Update/Add/DrawInto)がlookup経由。`ComponentModel.h`: skinned idフィールド保有、**dtorでRelease**(unique_ptr model_でコピー不可/move未生成=単一所有者)。→night11の「`~ComponentModel(){}`空=解放API無し」を解決。
- 検証: `--scene-cycle=8`(Scene.cpp既存hook・既定OFF)→**20登録/20解放(均衡)、slots=5有界、終端`live=0 free=5`**、`e4_scene.log`交互`live=`。16周期(前回)では40/40。
### P2 PickUpアニメ登録(実装)
- `PoyPoy_Player.cpp` SetAnimationへ**`{"PickUp",".../Anims/Lift.mv1",1,1.0f}`**追加(night11発見の未登録名ギャップ埋め)。`NativeSkinnedRegistry`へ**anim file dedupe(`fileToClip`)**=同一fbxはalias化で**clips=4維持**(`alias of Lift.fbx`)。
- 一時検証(後復元): `ComponentPlayerState.cpp:31-34`+`ComponentStatePickUp.cpp`のコメント解除で`fade inst=1 clip='PickUp' blend=0.20s`確認→**両ファイルgit-clean(元通り)**。PickUp状態機は現行フローでlegacy-dead(既定経路維持)。
### P4 native入力(実装)
- `System/Input/InputBackend.h`=`UseNativeInput()`(`--input-backend=native`、既定=DxLib)。facade署名不変。
- `InputKey.cpp`=`FillKeysNative`: **`KEY_INPUT_*`はDirectInput DIKスキャンコード**(DxLib.h:SPACE=0x39/W=0x11/UP=0xC8)で**VKではない**=素朴`GetAsyncKeyState(vk)`fillはgameの読むindexと不一致(今回発見の根因)。`dik_to_vk()`表(grepで判明した使用24コードのみ)でVK変換→読出し。
- `InputMouse.cpp`=Win32 cursor/`GetAsyncKeyState`(VK_L/R/MBUTTON)branch。`InputPad.cpp`=XInput→`DINPUT_JOYSTATE` shim。**DxLib `XINPUT_STATE`衝突回避**に`#define XINPUT_STATE KiloXInputState`ラップ必要。
- **重要(入力arch)**: imguiは`SystemMain.cpp:368`で**DxLib mouse直呼び(無条件)**→`--input-backend`flagは**Input:: facade消費者のみ**影響(カメラルック`ComponentCameraController.cpp:44-49`、editor pick`Scene.cpp:1190`)。**二重供給なし**(nativeはfacade bufferのみ書込)。
### 検証(E4-E/P4)
- native keyboard E2E: title `SPACE`→InGame、`W`→**`fade inst=1 clip='walk' blend=0.20s`**(`e4e_nat_clean_title/walk.png`)。**dxlib既定と同一**(`e4e_dx_walk.png`=同live=5/same blend)。P5=keyboard等価PASS。
- mouse native smoke=無 crash/Responding=True(imguiはDxLib給fedでflag非依存)、**詳細mouse-look/pad=要実機(パッド無硬件)**。
### 回帰(今回全PASS)
- **Debug/Release** × {default/nm/sk/all3/`--input-backend=native`/`--ui-backend=dxlib`} 9構成=Responding=True+ショット(`p6_dbg_*.png`/`p6_rel_*.png`)。
- probe: skin-probe **PASS CTL fade=1**、`--dx11-loop` **DX11_LIVE PASS frames=300 fpsAvg=199**、`--dx11-coexist` **frame=600進行 Responding=True CB ptr健全**。lifetime `--scene-cycle=8`=**20/20均衡**。30s native入力ロングラン=**全check Responding=True+walk fade12回**。
- 一時診断(fill log/IsKeyDown log/Title probe/DiagSpace)は**全除去**(git diff確認)。
### Default ON評価(切り替え無し=指示通り)
- **skinned**: lifetime①解決→②WoodenCrate.mv1+③結晶shading方針決まれば既定化候補(現flag裏)。models: ②③がブロッカー。tonemap: 素blitで<=1.0中立/>1.0 clamp。input: **keyboard等価確認済だがmouseはfacadeのみ(imgui=DxLib給fed不変)・pad無ハード**→**既定はDxLib維持**(native-only自己充足は未達)。


### 実装(小ノブ1点のみ)
- `NativeModelRegistry.cpp`にper-material emissive scale表`g_emissiveScaleByMaterial={{"Crystal_1",0.15f}}`+全体override **`--native-emis-scale=<f>`**(既定1.0、loadMatData適用、ログ`emisScale=`)。トーンマップ/露光は根拠なし為**無変更**。
### Emissive校正結論(実測)
- MV1 ground truth=`e4c_mv1_bigcrystal.png` med=(86,124,147)/p95=(117,146,168)。Crystal.mv1バイナリ内テクスチャ参照=**nativeと同一atlas**→差分はシェーディング。
- Tonemap=**素blit(カーブ無し)**、HDR=**R16G16B16A16_FLOAT**(SystemMain.cpp:341)→>1.0は最終画面でそのままclamp。
- **emissive=0(`--native-emis-scale=0`)でも結晶ほぼ白**(`e4d_cal_k000/k005/k015/k030`)→白さの原因はemissiveでなく**albedo atlas明部facet×Lambert(0.32+0.60d)+rim0.25**。ノブ効果<2/255。表値0.15=微発光として採用。残差はnative簡易シェーディング段(coexist PBR層でteal再現済み)→**記録のみ**。
- 教訓: 全画面統計はHUD(imguiシアン)汚染→位置確認cropのみ使用。
### アニメ回帰(Idle/Walk/Throw/Lift)
- `e4_native_skinned.log`: 自機inst=1 **idle→walk→idle全部`blend=0.20s`**(ゲームblend_timeミラー)/AI複数回。
- **発見**: pick-upは**未登録名"PickUp"**(ComponentStatePickUp.cpp:18)、登録は"throw"→Lift.fbx=**lift/throwクリップは両側で一度も再生されない既存ギャップ**(DxLib側同様)。推奨=`{"PickUp", Lift.mv1}`追加 or 呼び出し名修正=ゲーム設定側=現スコープ外。
- スクリプト入力(W/S+SPACE、`e4d_pick*`)では衝突条件非再現→ゲームロジック変更なしで**probe側検証**: `--dx11-skin-probe`にIdle/Walk/Liftロード(**clips=4**)+**fadeTo palette blend検証**追加=`|A-M|=893117/|M-B|=809197/|A-B|=756846`≡0→**SKIN_PROBE PASS CTL_CHECK fade=1**。
### Default ON調査(切り替え無し)
- 登録可: Player1/Crystal/SmallCrystal/moon+Anims(fbx sibling全)✓。スキップ(ログ): **WoodenCrate.mv1欠損**(.fbx/.mtl/.blendはある→**旧gameでも不可視(ファイル存在checkでErrorFileNotFound)、fbx自体はgame_scene probeで健全**)、Stage00.mv1(fbx無)、Cube.x/Ring.x→**model毎DxLib fallback**。
- ブロッカー: NativeSkinnedRegistryに**Remove/解放API無し**(`~ComponentModel(){}`空)→シーン往復でinstance増(現構成は有界)。
- 切り替え条件: ①instance Remove API、②WoodenCrate.mv1資産、③結晶明るさ方針(シェーディング段)、④Release回帰(済)、⑤シーン往復/長時間。
### E5調査(入力・実装なし)
- DxLib入力API面=**計8関数/3ファイル**(Key: GetHitKeyStateAll×1/Mouse: GetMousePoint・GetMouseInput・SetMousePoint/Pad: GetJoypadNum×2・GetJoypadDirectInputState)。ゲーム側=**Input:: facadeのみ**7ファイル(うち2=Sample)。
- delta=SystemMain.cpp:73の`GetNowSysPerformanceCount`(QPC由来)→置換は1対1。
- 推奨=**ポーリング型(GetAsyncKeyState+GetCursorPos+XInput)**=現polling意味論保存・imgui win32 backendとの二重供給回避。実装はplan(E5)の全面playtest協力後に。準備完了(3ファイル分離済み)。
### 回帰(今回全PASS)
- Debug: default/nm/sk/all3/`--ui-backend=dxlib`(`e4d2_dbg_*`6枚Responding=True)、Release: default/all3(`e4d2_rel_*`)。
- probe: skin-probe **PASS(clips=4 CTL fade=1)**、`--dx11-game` **DX11_GAME_SCENE PASS**、`--dx11-coexist` **8280frames安定**、`--dx11-loop` **DX11_LIVE PASS fpsAvg=198**。change後all3 30s Responding=True。

## 2026-12-09 (night10c) — Stage4 E4-C: nativeテクスチャ/マテリアルマップ + skinnedクロスフェード — **実装・検証PASS(既定は旧MV1経路)**
### 実装
- 新規 `src/System/Graphics/NativeTextureCache.h/.cpp`: 既存`TextureLoader`(GDI+)**再利用**でRGBA8→**共有DxLib device**(新規Device/SCなし)へSRV化(R8G8B8A8_UNORM/1mip/linear-wrap sampler)。パスキーcache(大小無視)+失敗negative cache。全成否を`e4_textures.log`に記録。`LoadFromMaterial(fbx)`=material #0のDIFFUSE/EMISSIVEテクスチャkey読出→生key/fbx相対/`<fbxbase>.fbm/`順で解決(**埋込key`*`=非対応・無代替=ログ**)。
- `GameRender`: VSがuv出力(TEXCOORD2)、**kPsMatCodeがテクスチャ対応**(t0=albedo tint×/t1=emissive、texFlagsでゲート=**null SRV絶対サンプリングしない**)、CBDataMat 176→192B、`DrawMaterial(...,baseSrv,emisSrv=nullptr)`(既存呼び出し互換)。既存Draw/PS無変更。
- `SkinnedMesh`: `Vertex.uv`(UV0)。`SkinnedRenderer`: `ClipVertex.uv`+VS/PSへt0(albedo tint)/t1(emissive加算)ゲート、`Draw(...,baseSrv,emisSrv=nullptr)`。`NativeSkinnedRegistry`がPlayer1のalbedo/emission読→全インスタンス共有。
- **emissive合成変更(根拠駆動)**: 加算`color+map`→**乗算`color×map`**。加算ではcrystal(emissive 1.498+map平均teal)が全面白飛躍→MV1(albed柄=dark navy+tealハイライト)と不一致。乗算で**teal発光+facet柄=MV1近似**。
- **クロスフェード(E4-C-D)**: `SkinnedMesh::BuildPaletteBlend(clipA,tA,clipB,tB,w)`=**per-joint TRS blend(pos/scale lerp+最短弧slerp)→hierarchy→palette(1セット)**=2モデル重ね描きなし。`SampleTrack`→`SampleTrs`+合成にリファクタ(既存挙動不変)。`AnimationController::FadeTo(clip,restart,dur)`(0=instant=従来動作、blend中はfrom側も進め`blendW_`で合成)。`NativeSkinnedRegistry::SetClip(+blend_time)`。**`ComponentModel::PlayAnimation`がゲームの`blend_time`(既定0.2s)をそのままミラー**=ゲームロジック無変更。
### アセット解決実測(`e4_textures.log`)
- mixamo残骸key `'../../../../home/app/mixamo-mini/tmp/....fbm/AlbedoWizardBody.png'` → **ファイル名一致で`Player1.fbm/`解決(代替なし)**。Crystal系`'RPG CRYSTALS\SHARED TEXTURES\Crystal_1_AlbedoTransparency.png'`→`Crystal.fbm/`✓。全ロードOK(moon 1263×481, wizard 1024², crystal 4096²)。
- **alpha実測**: albedo平均A=254–255=**全アセット不透明**→半透明キュー適用対象ゼロ(機構は稼働準備状態)。
### 検証(`E4_EVIDENCE/`)
- **静的**: `e4c_tex_nm_tone2.png`=結晶が**teal facet柄+発光**(従来は全面白)、MV1側ground truth`e4c_mv1_bigcrystal.png`と同傾向(結晶色=アセット由来確認)。moon=灰パターン×lightでMV1と同一感。
- **skinned**: 全キャラ**dark robe柄**(無地白→テクスチャ化)、`e4c_crop_left_player_native.png`。
- **クロスフェード**: `e4_native_skinned.log`に**`fade ... blend=0.20s`がidle→walk/walk→idle両方向で記録**(ゲームのPlayAnimation呼び出しと一致)。blend中(100ms)/解除後のスクショ`e4c_anim_blendD_native`/`e4c_anim_afterfade_native`=破綻なし。
- **回帰(全件新規保存)**: Debug既定/nm+sk/all3/`--ui-backend=dxlib`(`e4d_*`4枚PASS)、`--dx11-game`/`--dx11-coexist` PASS、`--dx11-loop`=**DX11_LIVE PASS** fpsAvg=198(自動終了=設計)、Release 既定/all3/nm+sk PASS(`e4d_rel_*`)、ロングラン 既定/all3 35s Responding=True。
### 既知・次段階
- native結晶の**発光強度がMV1より明るい**(emissive強度は1点調整パラメータ)。WoodenCrate.mv1不在(引続き報告のみ)。E3`--native-dbgdraw`黒は凍結維持。

## 2026-12-09 (night10b) — Stage4 E4-B: アニメモデルのskinned native化 + 結晶素材データ — **実装・検証PASS(既定は旧MV1+AttachAnim経路)**
### E4-B-A 実装
- `SkinnedMesh`拡張(既存システム再利用): `LoadAnimation(path)`(各`.mv1`アニメの`.fbx` siblingからclip追加・mesh不要)、clip名取得、`UseRestCorrection()`(バインド正規化)、診断getter(`BoneNodeMissing`/`LastUnmappedChannels`/`LastUnmappedNameSample`)、`ExtractClip`リファクタ。**チェーン`raw*palette*fit*model`の固定順は不変**。
- 新規 `src/System/Graphics/NativeSkinnedRegistry.h/.cpp`: flag **`--native-skinned`(既定OFF)**。bone/チャンネルは**名前照合のみ**(未マッピングはログ+登録中止。index推測禁止)。アセット単位のmesh/clip共有+インスタンス単位`AnimationController`。描画は`NativeModelRegistry::DrawPass`(E0サンドイッチ)内で静的キュー後。
- `ComponentModel`: `SetAnimation()`で登録(`Load()`より後の呼び出し順に対応)、`Update()`と`PlayAnimation()`でDxLibアニメ状態をミラー(**DxLib `animation_`がロジック駆動のまま**=ゲームロジック無変更)、`Draw()`でキューしてMV1描画スキップ。
- **キャリブレーション実測**: skinned fit空間(=FBXメッシュ頂点=エクスポートZ-up)とMV1(=engine Y-up)は**y/z入れ替え+uniform scale=115.2493**で完全一致(静的pathがノードツリー変換でMV1空間を得ていた事実と整合)。cal=SwapYz*S(115.2493)*T(MV1中心)を登録時算出(非uniform時はWARNING)。
### E4-B-A 検証(`E4_EVIDENCE/`, log=`e4_native_skinned.log`)
- 5インスタンス(Player/NPC×2/Dummy×2)全件登録成功。アニメclipマッピング: Player1.fbx内蔵1+idle/walk/throw各1。Idle=52ch中**未マッピング14=Ring/Pinky指骨=Player1の40骨リグに存在しない骨(実害なし)**。
- InGameスクショでキャラクターが**直立・正サイズ・衝突カプセル内**(`e4b_skinned_swap1`/`e4b_animB`)。3.5s間隔の2ショット比較で**複数キャラの腕/体幹ポーズが変化=skinnedアニメーションがnative側で進行中**(`e4b_idleB/C.png`)。
### E4-B-B 実装(結晶素材=アセットデータ駆動)
- `GameRender::DrawMaterial(handle, model, baseColor(α), emissive, view, proj)`: emissive加算+baseColor.a出力のPS variant(新CB176B+PS)。**既存Draw/PS/CBは無変更**。
- 登録時にFBX material #0(diffuse/emissive/opacity)を読込→`NativeModelRegistry`で**不透明/半透明キュー分割**(半透明=**アセットopacity<1のみ**。背面→前面ソート+depth test ON/write OFF+SRC_ALPHA/INV_SRC_ALPHA、pass末尾で不透明state復元)。
### E4-B-B アセット実測(重要)
- Crystal/SmallCrystal: material `Crystal_1` = **emissive=(1.498,1.498,1.498) HDR**, diffuse=白, **opacity=1.000** → **現状アセットに半透明メッシュは存在しない(ソート/DS write OFF機構は稼働準備済みだが適用対象ゼロ)**。moon=emissive 0, Player1(WizardBody)=emissive (1,1,1)。結晶の色味はテクスチャ由来(`--dx11-coexist`のPBR側でteal再現済み)→**nativeテクスチャ段階は次期**。
### 回帰(全件`E4_EVIDENCE/`保存)
- Debug/Release ビルドPASS(0 error)。既定(`e4c_default`)/`--native-models`(夜10済み)/nm+sk(`e4b_mat1`,`e4c_longrun_all`)/skのみ(`e4b_idleB/C`)/nm+sk+nt(`e4c_all3`)/`--ui-backend=dxlib`(`e4c_uidxlib`)/`--dx11-game`(`e4c_probe_dx11-game`)/`--dx11-loop`(**DX11_LIVE PASS** frames=300 exit0=**設計上自動終了**)/`--dx11-coexist`(`e4c_probe_dx11-coexist`)。
- ロングラン: 既定36s/nm+sk 35s ともResponding=True。Release既定/nm+sk PASS(`e4c_rel_default`/`e4c_rel_nm_sk`=196fps)。
### E4-C アセット調査(報告のみ・無変更)
- **WoodenCrate.mv1は不在**(同ディレクトリにWoodenCrate.fbx+mtl+3タテクスチャのみ)→現在の木箱は描画対象なし=アセット欠損(レンダラ側未対応のまま報告)。`Ground.mv1/.fbx`はゲームから未参照(PoyPoy_Groundの実体は**moon.mv1@0.005**=主ステージ)。`Anims/{Idle,Walk,Throw,lift}.fbx`全在(13–15MB/各=メッシュフルコピー埋め込み)。`HumanM@MagicAttackDirect2H01.fbx`(614KB)=未使用(.mv1なし)。Crystal/SmallCrystal.fbx=約40MB/各(テクスチャ埋込)。Cube.x/Ring.x/Stage00.mv1に.fbx siblingなし(想定通り非登録)。
### 既知問題
- nativeに**テクスチャ/マテリアルマップ無し**(結晶=白+emissive、キャラ=白Lambert)。色再現にはテクスチャ段階が必要。blend_time(0.2sクロスフェード)はnative側未対応=ハードカット。Throw/Lift再生時のskinned回帰は本次検証範囲外(clipは登録済み)。E3の`--native-dbgdraw` InGame黒は引き続き要調査(E4-Bとは無関係)。
## 2026-12-09 (night10) — Stage4 E4-A: staticモデル描画のnative化 — **実装・検証PASS(既定は旧MV1経路)**
### 実装
- 新規 `src/System/Graphics/NativeModelRegistry.h/.cpp`(ASCIIのみ): 静止モデルのnative描画レジストリ。`--native-models`で有効(**既定OFF=旧MV1描画のまま**)。`ComponentModel::Draw`で`{handle, world}`をキューし、`SystemDraw`の`Scene::Draw()`直後・`DebugDraw3D::Flush()`前に**HDR RTV+engine DSV+viewport**へ一括pass(§8準拠: `RenderVertex()`→自前OM state(不透明blend+depth test LESS_EQUAL/write ON)→`GameRender::Draw`×n→`RefreshDxLibDirect3DSetting()`)。b10供給元=`ComponentCamera::GetViewMatrix/ProjectionMatrix`(**計画書E4前提=既存カメラ行列と同一供給**、`SetViewProj`経路と一致)。
- `ComponentModel`: `native_mesh_`追加。`Load()`成功時flag ONかつ**非アニメ**なら`.fbx` siblingを`GameRender::LoadMesh`(惰性Init=共有DxLib device借用)+**MV1参照メッシュAABBとのサイズ/中心fit(per-axis scale+center offset)**を計算し登録。`Draw()`でflag ON・非アニメならMV1描画を**スキップしてキューのみ**。衝突/コリジョンupdate/アニメ/あたり判定は完全無変更(案a準拠)。`SystemMain.cpp:530`→hook 1行+include。
- アセット実態(flag ON起動ログ=`e4_native_models.log`): 登録=**moon.mv1(h=1, fit=1.0000/1.0000/1.0000=FBX=MV1同尺寸確認)**, Crystal(h=3, z fit +…), SmallCrystal(h=4), Player1(登録されるがアニメのため描画はDxLibのまま)=**fit scale全件1.0**。skip(兄弟fbx無し=想定通り)=Stage00.mv1/Cube.x/Ring.x。WoodenCrateはmv1不在で元々描画なし(無変更)。
- ⚠シャッディング=**GameRender簡易Lambert+rim(計画書E4段階1)**。MV1内蔵テクスチャ/マテリアルは非再現(結晶=無地灰・地形=無地)。素材/PBRは次段階(既記)。
### 検証(スクショ=`E4_EVIDENCE/`、既定回帰込み)
- **PASS**: 既定(`e4_default_final.png`)=textured moon/結晶緑/green colldbg/grid=**従来と同一** / `--native-models`(`e4_nm_final.png`)=地形・結晶が**native flat mesh+fit位置正しい**(結晶=collision wireframe内輪郭一致)/`--native-tonemap --native-models`(`e4_nt_nm_final.png`)正常。animated playerは両状態でDxLibテクスチャ描画=**スキニング未関与確認**。
- **新データ(要記録・E3系列)**: `--native-dbgdraw`単体=**Title正常/InGame全面黒**(E2当時InGame PASS報告↔現状不一致=**night8-9いずれかで入った回帰候補**。**`--native-models` OFF時はレジストリ完全非動作=E4導入コード起因ではない**が未究明。`--native-tonemap --native-dbgdraw` InGame=黒=m4と同型(`e4_nt_nd_ingame.png`)。`--native-dbgdraw --native-models`(及び三者同時)
=**シーンは描画されるがdebug layer線が全面欠落**(`e4_nd_nm_final.png`/`e4_all3_ingame.png`)=native model passの存在(blit前の追加`RenderVertex`+native描画)がpresent競合を「シーン側だけ」救い、debug線だけ落ちる不連続挙動。→**深掘りしない(E3凍結方針遵守)**。詳細=`E3_PRESENT_INVESTIGATION.md`追記。
### 所感(次段階への引き継ぎ)
- E4-A(静止モデル・b10共有・衝突DxLib残置)は成立=**描画native化とMV1衝突の独立(案a)を実証**。次=E4-B(animated=SkinnedMesh+AnimationController+bone-node変換で描画委譲)、素材(結晶透過/テクスチャ)=簡易CB→PBRの順。`regLog`(flag-gated)はアセットfit調整用に残置。

## 2026-12-09 (night9) — Stage4 E3: present黒故障の追加調査→**凍結確定(ユーザー承認)・probe全除去・E4へ**
### 追加診断(すべてTEMP、本日すべて除去済)
- readback probe(`--e3-dump*/--e3-dumpflip` 24bpp BMP、HDR/BB/flip前後5点)、OM/DS状態ログ(`--e3-logstate`+IDS)、緑clear診断(`--e3-gc`)、flush遅延(`--e3-flushlate`)、imgui無効(`--e3-noimgui`)、Scene::Draw直後RenderVertex(`--e3-rv`)、dump writerのOM捕捉→復元化(自己汚染低減)。
### 確定事実(詳細= `E3_PRESENT_INVESTIGATION.md`)
- **m4+`--e3-gc`=画面全体緑** → native blitの書き込み先=present面そのもの(night8の「present面はGetBackBufferラッパーではない(推定)」を**差し替え**)。
- **pre_flip OM/DS状態はm2(正常)とm4(黒)で同一、`ScreenFlip()`返り値=0両者** → 「flip時depth-state漏泄」仮説**棄損**(DebugDraw3D.cpp旧ROOT CAUSE記述は誤りとして訂正)。
- **bbテクスチャは`GetUseDirect3D11BackBufferTexture2D()`と同一オブジェクト・95flip安定** → backbuffer再作成仮説**棄損**。night8の「eng bb readback=0x80」は読みタイミング問題。
- **フレーム中間readbackは診断自体のブロッキング同期でDxLib遅延実行順が変わりrunごとに矛盾** → フレーム内readbackは単独確定根拠不可と判定。
- m1/m2/m3 PASS、m4=既知黒、m4+flushlate=黒+imgui消失(事実として再確認)。
### 判断(ユーザー正式承認)
- 単独成立機能(native tonemap単体/native debug単体=**両維持**)と未解決の組み合わせ問題を分離。**E3追加調査終了・凍結**。両既定OFFのまま。DxLib present内部機構に関する記述は**仮説として**記載(断定不可)。改善候補(順序再構成案=blit後最終ターゲットへのdebug描画)は記録のみ・未実装。
### クリーンアップ
- 全`--e3-*` probe/ヘルパをSystemMain/Tonemap/DebugDraw3D/ImGui/WinMainから除去。誤記コメント修正(depth built-in注、ROOT CAUSE注)。証跡は`E3_EVIDENCE/`へ集約(bmp=正本/png・log)。再ビルド0エラー、m1/m2/m3スクショ回帰PASS(after_m1/2/3.png)。

## 2026-12-09 (night8) — Stage4 E2: debug drawのnative化(grid/colldbg/frustum) — **実装・検証PASS(既定は旧経路)**
### 追加(新規)
- `src/System/Graphics/DebugDraw3D.h/.cpp`(ASCIIのみ、premake globで自動ビルド): 3Dデバッグ描画のseam層。API=`Line/WireSphere/WireCapsule/SetViewProj/Flush`。
  - **既定=旧経路透過**: `DrawLine3D/DrawSphere3D/DrawCapsule3D`をそのまま呼ぶ(既存動作の完全維持)。コマンドライン`--native-dbgdraw`でnative経路へ切替(A/B可。計画書の「define」に対し**実行時フラグ**に変更=単一exeで対照可能、逸脱として記録)。
  - native=**line-list VB**+vertex colorの単発shader( runtime D3DCompile、VS/PS)、b0=VP単CB。**GameRender同梱の行列規約を踏襲**(cbufferへ`XMMatrixTranspose(VP)`、HLSL側`mul(v, M)`)。z-buffer 2状態(test LESS_EQUAL/書込OFF と test OFF)でbucket分け。
  - Flush=WinMainの`DrawEffekseer3D()`後・`ImGuiDraw()`前=**blit後backbufferバインド時**に描画(恒久ルール§8の順序に準拠)。native描画前に`DxLib::RenderVertex()`→自前state→**`DxLib::RefreshDxLibDirect3DSetting()`**。Init失敗時は`g_native=false`で旧経路へ**自動フェイルセーフ**。
- カメラ供給: `ComponentCamera::SetCameraTransform()`のCurrentカメラ分岐(DxLibカメラ設定と同箇所)で`DebugDraw3D::SetViewProj(mat_view_, mat_proj_)`=**b10供給元と同一行列**(計画書E2前提)。DebugCamera時はDebugCamera自身がCurrent=従来動作追従。
### 呼出点置換(62箇所、引数はDxLibシグネチャと同一)
- `SystemMain.cpp`(grid 5)、`Graphics/Frustum.cpp`(z-ON 12+z-OFF 12(引数`false`)+sphere 8)、`ComponentCollision.cpp`(line 1+コメント内4)、`ComponentCollisionLine/Capsule/Sphere/Model`(計7)、`ComponentPhysics.cpp`(box wire 4+Jolt DebugRenderer.DrawLine/DrawTriangle 4+ポリゴンwire 3+コメント1)、`Scene.cpp`(picker ray capsule 1)、`Game/PoyPoy_Bomb.cpp`(Blast球 1)。各ファイルに`<System/Graphics/DebugDraw3D.h>`(Frustum.cppのみ同層`"DebugDraw3D.h"`)追加。Sample系5箇所は対象外(旧DxLib経路のまま)。
- ⚠nativeは**wireframeのみ**(DxLib `DrawSphere3D`のinsideColor塗り(Hex黒fill)は再現しない=デバッグ可視性の軽微な差異として記録)。
### 検証(スクショ 証跡`.tmp/kilo/e2_*.png`)
- Title(old/native): **地形wire+グリッド+軸gizmoがピクセル一致**(決定的状態)。InGame(old/native): grid正位置、結晶wire-capsuleがオブジェクト輪郭に一致、frustum(silhouette)可視=投影正。両経路ともゲーム進行/表示に異常なし。
- 回帰: 既定(旧debug経路)=grid/colldbg/frustum従来表示 ✓ / `--ui-backend=dxlib` ✓ Responding / `--dx11-game` ✓ / `--dx11-coexist` ✓ / **`--dx11-loop`はframe=480(≈8s)で正常終了code=0**(probe設計上の自己終了。クラッシュではない=coexist_status.txt末行に最終ログ)
- 長時間: native単一プロセス 45s×2本+60s併走確認(上記の通り**第2プロセスの自己終了(code=-1)は本番既定+既定でも再現する既存挙動**でE2由来ではないと判定。同時起動のA/B比較は不可=単プロセスでA/B運用)。
- native経路の単独安定性: 45s+生存、応答正常、メモリ増殖観察なし(60s併走A=278MB安定)。

## 2026-12-09 (night8) — Stage4 E3: ToneMapping blit native化 — **実装→組み合わせ依存で黒面故障(既定OFFのまま保留)**
### 実装
- 新規 `src/System/Graphics/Tonemap.h/.cpp`: `Tonemap::Blit(dest, src)`=native全屏triangle+PS(t0=HDR SRV、linear/clamp、passthrough=現ps_tonemapping.fxと同一動作)。**既定=OFF、`--native-tonemap`で有効**。失敗時false返却→SystemMainは旧`CopyToRenderTarget`へフォールバック(既存経路完全維持)。
- `src/System/SystemMain.cpp:539`: `if(!Tonemap::Blit(...)) CopyToRenderTarget(...)`。
### 単体結果(PASS)
- Title: 旧blitとスクショ差分=**UI動的領域のみ51px/115200**(地形wire+テキスト0=ピクセル一致)。InGame単体(`--native-tonemap`のみ): 全面正常表示。
### 故障MODE(未解明・既定OFFの理由)
- **`--native-tonemap --native-dbgdraw`同時有効時、DX描画面全体が黒**(imgui UIのみ表示、ゲームロジック/タイマ進行)。測定: **HDR readback=正常シーン内容**(地形/キャラ可視)/**engine backbuffer texture readback=一様0x80**=Blit先のpresent面が書き込まれていない=**DxLibがpresentしているのはGetBackBuffer()ラッパーのtextureではなくDxLib内部present copy**。
- 変種実験4本(RefreshDxLibDirect3DSettingをBlit/Flush両方に入れる・両方外す・FlushのRenderVertex除去)すべて黒再現=単一レイヤーのstate回復手順では解決しない。DebugDraw3Dの**native Draw()**とnative blitの同フレーム共存がDxLibのflip/present機構と衝突している(推定)。
- 停止判断: E3は実装済み・単体合格・ただしnative debug層との組み合わせでpresent黒故障=**このまま既定化不可**。`--native-tonemap`は診断用フラグとしてコードを残置(既定OFF)。次セッション=**DxLibのScreenFlip/present内部機構(swapchain index管理/off-screen copy)調査タスク**(計画書§6 E3結果欄に詳細)。
### 証跡
- `.tmp/kilo/e3_nat_title.png`(単体=旧一致), `e3_nat2b_ingame.png`(黒MODE), HDR readback確認(黒MODE時=コンテンツ有)・backbuffer readback(黒MODE時=0x80固定)。TEMP probe/`--e3-diag`/readbackコードは本番除去済。

## 2026-12-08 (night7) — Stage4 E1既知問題 原因確定・修正 — **RESOLVED(検証+全回帰PASS)**
### 根本原因(実測特定・推測オフセットではない)
- `ImGuiConfigFlags_ViewportsEnable`有効時、**imguiのbg draw listの頂点はmain viewport=スクリーン絶対座標系**で解釈される(imgui 1.89WIPの正規仕様。backend ortho=[`dd->DisplayPos`, +DisplaySize]=[(128,111)..(1408,831)]→viewport、検証済み標準)。
- E1呼び出し側が**client相対座標**(タイマ`(24,20)`等)を渡していた→スクリーン座標(24,20)=**窓外左上**と解釈→タイマpanel/1P panel(x=28)完全オフスクリーン、Title「PoyPoy」=約-120px左の位置(画面端で切欠け)で描画。
- 当初の誤診(「フォークのclip異常」「PrintWindowアーティファクト」)要因: ①PrintWindowのビットマップ=**窓全体(タイトル+メニュー)を(0,0)起点に描画**→client起点がビットマップ(8,31)に見え全計測がずれた。②backbuffer staging read(`GetUseDirect3D11BackBufferTexture2D`)は**全黒=DxLib flip切替で読み先が現描画先ではない**。③最終決着=probeの純赤グリッド実測:**imgui頂点(1200,620)→ビットマップ(1080,540)=-(120,80)オフセット**が窓構造(左枠8/タイトル+メニュー+境界=31+.../client上端111)と一致。窓rect=(120,80)-(1416,839) client=(128,111) WorkPos=(128,129)※メニュー18px。
### 修正
- `src/System/ImGui.h`: `inline ImVec2 ImGuiViewportOrigin()`追加(`GetMainViewport()->Pos`返却。**ViewportsEnable無効時は(0,0)で両設定正解**)。
- IMGUI経路のみclient→viewport変換適用: `PoyPoy_UI.cpp`(drawTimerImGui/drawPlayerPanelImGuiでpx/pyに+vp)、`PoyPoy_Title.cpp`、`PoyPoy_GameOver.cpp`(AddText座標に+vp)。CPUロジック・DxLib経路無変更。
### 検証(スクリーンショット実測・証跡`.tmp/kilo/e2_*.png`/`e3_final_*.png`)
- InGame: タイマ`01:18`+TIME+1P/2P/3P/4Pパネル+顔+HP **全件正位置**(timer領域navy=6611/6678)
- Title: 「PoyPoy」「Press SPACE」完全表示 / GameOver: 「GameOver」完全表示(自動遷移3s→一時`>=30000.0f`化で撮証→復元済)
- 回帰: `--ui-backend=dxlib`タイマnavy=5491 ✓ / `--dx11-game` Responding ✓ / `--dx11-loop` Responding ✓ / `--dx11-coexist` f=2040 cyan=10070+CB復元 ✓ / 既定IMGUI ✓
- 一時diag層`--e1-probe`(E1Probe.h/.cpp+WinMain hook)および`e1_probe.txt`検証後に完全除去。`data/Game.ini`原状復元。

## 2026-12-08 (night6) — Stage4 E1: HUD/タイトル文字のimgui化(UI_BACKEND) — **実装・回帰PASS(既知の描画位置問題1件残存)**
### 追加・変更
- 新規 `src/System/Utils/UIBackend.h`(header-only): `UI_BACKEND`実行時切替(`--ui-backend=dxlib`=旧DxLib UIのA/B比較用、**既定=IMGUI**)。ロジック側無依存(`LateDraw()`内分岐のみ)。既存DxLib UIコードは両系統維持(ロールバック可)。
- `src/System/ImGui.h/.cpp`: フォンアトラスへmeiryo **48px(HUD/ASCII)** と meiryo **256px(Title/GameOver、glyph range="PoyGameOver"+space限定)** を追加し `GetUIFontHud()/GetUIFontTitle()` 公開。⚠**fork版imgui(1.89.6WIP)のフォントアトラスは単一テクスチャ(マルチページ非対応・上限~8.4M px)で、超過するとglyphベイクが黙って欠落**→当初計画の64/512pxは不可(実測で判明)。48/256限定range(計~4.8M px)で解決。
- `src/Game/PoyPoy_UI.h/.cpp`: `LateDraw()`にIMGUI枝 + `drawTimerImGui/drawPlayerPanelImGui/drawFaceImGui`新設。タイマパネル+`{MM:SS}`/`TIME`/`{n}P`/顔プリミティブ(角丸+目+カプセル口。`AddEllipseFilled`は本コピーに不存在)/`RETIRE!`/HP(中央寄せ+比率で緑→赤補間)を**同一図形・同一色(COLOR_*定数共用、`toImU32(COLORREF)`)・同一値源**でbg draw listへ変換。`face*.png`(現存せず)追加時に備えグラフハンドル→SRVキャッシュ+`AddImage`経路実装、`Exit()`でDeleteGraph前にSRV解放。
- `src/Game/PoyPoy_Title.cpp`/`src/Game/PoyPoy_GameOver.cpp`: `LateDraw()`にIMGUI枝(Title=`PoyPoy`+点滅`Press SPACE`、GameOver=`GameOver`)。**入力・シーン遷移・CPUロジックは無変更**。
### 検証(ビルド0エラー・スクショ実測)
- IMGUI: Title巨大文字+`Press SPACE`、InGame=4パネル+顔+2P/3P/4P+HP、GameOver=遷移経路無しのため`data/Game.ini Start="PoyPoy_GameOver"`一時的変更で表示確認(後戻し済)。
- 回帰: `--ui-backend=dxlib`=旧DxLib UI正常(タイマpanel暗青=5369検出)、`--dx11-game`=E1後もResponding=True/クラッシュ無し。imgui FPS窓/Debug GUI正常。
- **既知の問題(原因未確定・fork版imgui固有・E1実装側の欠陥ではない)**: IMGUI後端で**タイマパネル(24,20)周辺のbg list描画が左上に現れない**。bg list自体は動作: 全画面半透明赤フラッシュと(600,100)の純青rectがPrintWindowバックバッファに到達(検出)。ただしフラッシュの可視bbox=ビットマップ(8,50)-(1158,638)=**全client(0,0)-(1280,720)≠** → fork版imgui main viewport(窓pos≈モニタ2 origin(2040,0)+ViewportsEnable+EnableDpiAwareness)の**座標/クリップ対応が恒等でなく上端~y<50が切れる挙動**。下部(≈y584+)パネル系は期待位置で正常表示。対照確認は`--ui-backend=dxlib`で可。深掘りはフォーク調査タスクへ(計画書E1結果に経緯・証跡記録)。
- 証跡: `.tmp/kilo` の `e1_final_imgui.png`/`e1_final_imgui2.png`/`e1_final_dxlib.png`/`e1_blue.png`/`e1_flash.png` ほか。TEMP診断コード(e1_diag.txt出力/フラッシュ/青rect)は除去・ファイル削除済。

## 2026-12-08 (night5) — Stage4 E0: DxLib/Native DX11 同一フレーム共存実験 — **PASS(実装+検証完了)**
### 追加(新規)
- `src/System/Utils/DxCoexistLayer.h/.cpp` — E0層(ASCII only、premake globで自動ビルド)。`Init()`(DxLib_Init後: device=`GetUseDirect3D11Device()`、bb=`GetUseDirect3D11BackBufferTexture2D()`、staging読取tex、GameRender Init+LoadMesh(SmallCrystal)、ParticleManager Enable+hanabi)。`Update()`(結晶軌道+粒子tick)。`Draw()`(=`RenderVertex()`→backbuffer RTV/DSV+viewport/scissor再bind→**自前透視カメラ**でGameRender結晶+ParticleManager加算粒子→CB/ピクセル/スクショ記録→**即`RefreshDxLibDirect3DSetting()`**)。`Shutdown()`。フラグなし時は完全不活性
### 接続(最小)
- `src/System/Utils/EffekseerStub.cpp` — `UpdateEffekseer3D()/DrawEffekseer3D()`がcoexist層を呼ぶのみ(既存stubのLoad/Play側は無変更)
- `src/WinMain.cpp` — `--dx11-coexist`判定+`DxCoexistLayer::Init()`(3行)+`Shutdown()`(1行)。既存オプション/本番フロー無変更
- `src/System/Utils/RenderProbe.cpp` — `WritePngRGBA`をanonymous namespace外へ移動し外部リンケージ化(実装同一・呼び出し側無変更)
### 検証(すべて合格)
- **同時表示**: MV1(地形/グリッド/PoyPo/Press SPACE)+GameRender結晶(回転)+ParticleManager粒子(軌道)+HUD(タイマ/2P3P4P)+imgui(Debug/FPS/edi gizmo)が同一フレーム内。窓スクショ`coexist_window_f130/f400.png`、シーン遷移後も継続
- **数値**: `coexist_status.txt` — cyan結晶ピクセル=9269(f=120、フォーマット補正後)、crystalProj=[640,359](画面中央)、粒子active=10-12、f=120→2400(40秒+)継続、Responding=True
- **CB競合=なし**: `LogCb`(PS/VS b0,b4,b10,b11ポインタ): before(DxLib b0)→after(ours b0)→**refresh(beforeと完全一致復元)**、b10/b11不変
- **順序**: フック点=全DxLibプリミティブflush済(CopyToRenderTarget末尾SetRenderTarget→RenderVertex)でnative→Refresh→imgui無影響
- **回帰**: `--dx11-game`=DX11_GAME_SCENE PASS(modelsLoaded=3/3 sceneObjects=5)、`--dx11-loop`=DX11_LIVE PASS、本番(フラグなし)8秒起動+Responding=True
### 発見(重要・計画書に反映済)
- **ゲーム3DはDxLibカメラ不使用**(フック時eye=2D ortho既定(640,360,-623))→3D行列供給=`ComponentCamera`のnative cbuffer **b10**。E4のカメラ共有方針=b10供給元と同一行列(→DxLibカメラAPI除去はE4に非依存)
- DxLib backbuffer=**R8G8B8A8_UNORM(28)**(独自swapchain=B8G8R8A8と逆)。readback/PNG/検査はフォーマット分岐必須
- DX11 Device getter名=**PSGetConstantBuffers/VSGetConstantBuffers**(GetConstantBuffersではない)、4x4 load=**XMLoadFloat4x4**(XMMatrixLoad/F4x4は当SDKで不可)
- **既存DxLib描画/ScreenFlip/Effekseer/衝突/ロジック: 一切変更なし**

## 2026-12-08 (night4) — Stage4 第4歩: WinMain描画経路調査(コード変更なし)・`RENDER_MIGRATION_PLAN.md` 作成
### 調査範囲(実コード読解+bgエージェント全量棚卸し、すべて読み取りのみ)
- メインループ全行追跡: `WinMain.cpp:266-308`(ProcessMessage→SystemBeginFrame→native SetRenderTarget/Clear→clsDx→Input*Update→ImGuiUpdate→SystemUpdate→stub Effekseer→GameDraw(空)→SystemDraw→DrawEffekseer3D(空)→ImGuiDraw→SystemEndFrame→ScreenFlip)
- `SystemDraw`(`SystemMain.cpp:498-544`)のHDR/ToneMapping全経路: HDR RT native clear→grid(`DxLib::DrawLine3D`)→`Scene::Draw()`→backbuffer RT→`CopyToRenderTarget`=`DxLib::DrawPrimitive2DToShader`(`Render.cpp:326`)=トーンマップ実体DxLib→ShowFps(imgui)
- 実ゲームのdrawドライバは`Scene::Base`系統(`GameInstance::GameDraw/GameUpdate`は完全空)。開始シーン=`data/Game.ini:30` `"PoyPoy_Title"`
- エンジン3D経路の正体=**DxLibのDX11上に建ったカスタムレンダラ**: device/context=`GetUseDirect3D11Device()/Context()`(`Render.cpp:27-28,54-65`)、テクスチャは`LoadGraph`→`GetGraphID3D11Texture2D/RTV/DSV`(`Texture.cpp:57-59`)借用、RT生成はnative。最終ジオメトリ提出はDxLib MV1(`Model.cpp:270/359/388`)と`DrawPrimitive2DToShader`。**Device二重生成は不要(エンジン自体が借用実装済み)**
- A/B/C分類完了(詳細=`RENDER_MIGRATION_PLAN.md` §3): A=HUD文字(`PoyPoy_UI/Title/GameOver`)+debug draw多数 / B=Model/Animation/Texture/Render blit/Shader/衝突(`ComponentCollision*`約1500行MV1 poly coll)/入力 / C=入力(`GetHitKeyStateAll`/`GetJoypadDirectInputState`/`GetMouseInput`)・delta time・hwnd系・色定数(`Precompile.h`)
- 共生存メカニズム実証(エンジンが既に実行中): native RT切替前に`RenderVertex()`=DxLib保留flush(`Render.cpp:158`)、native描画(imgui)後に`RefreshDxLibDirect3DSetting()`(`ImGui.cpp:267`)。→ 規約として移行計画へ固定
- 無DxLib移行資産の棚卸し: `GameRender`/`SkinnedRenderer`/`SkinnedMesh`/`AnimationController`/`Particle`/`RendererDX11`/`TextureLoader`(GDI+・probe専用使用)
- 未対応の残課題の特定: Tonemap native化・入力native化・native line-list debug・DDS decode・衝突(Jolt castRay無ヒット=**未解決**、board実証)・`KEY_INPUT_*`定数漏洩・`ConvScreenPosToWorldPos`(picking)
- ImGui fonts: imgui側TTF(meiryo.ttc 16pt日本語使用済・`ImGui.cpp:144-145`)、DxLib DrawString日本語とは無関係=HUD置換時に解決済み状態
### 成果物
- 新規 `RENDER_MIGRATION_PLAN.md` — ①A/B/C全量分類(ファイル行番号付き) ②DX11共有環境詳細(借用パターン/lifetime/state干渉/CB slot) ③段階計画E0〜E7(各段階: 変更対象ファイル/置換API/依存/リスク/検証項/playtest/ロールバック) ④リスク・決断ゲート(Jolt衝突=E6前に必須、E4は描画native化と衝突DxLib残置が技術的に独立と確認) ⑤恒久ルール(二重Device禁止/native描画前`RenderVertex()`+後`RefreshDxLibDirect3DSetting()`/DxLib tex slot 0-2のみ/HDR順序)
- **E0(最初の一歩)の推奨先=置換対象を空stubの`DrawEffekseer3D()`に選定**: 既存描画を壊さない×MV1後・imgui前の位置×本来のFX後継予定地×新層のInit(device,ctx)設計がDxLib device直結可能。フラグ`--dx11-coexist`で結晶+粒子+imgui+HUDの同時描画を同一device/RTV/DSVで実証予定(実装は次段階)
- PROGRESS.md/CHANGELOG.md 更新
### 検証
- コード一切変更なし、回帰リスク=ゼロ(再ビルド不要と判断)
- 既知回帰(`--dx11-game`/`--dx11-loop`/`--dx11-skin-probe`)は前ステップ状態維持(このステップで触れていない)

## 2026-12-08 (night3) — Stage4 第3歩: skinned描画層を `System/Graphics` へ抽出、GameSceneObject skinned接続
### 追加(System/Graphics)
- `SkinnedMesh.h/.cpp` — skinnedアセット。assimpデータはLoad時に全量コピー(キー時刻は秒正規化)でimporter依存を排除。骨パレットは検証済み連鎖を踏襲: `palette[b]=boneOffset[b]*globalWorld[b]*correction`(correction=bind(t=0)の逆、raw頂点空間でbind=I)。`BuildPalette(clip, time)`で任意クリップ/時刻を生成。fit=raw AABB中心+uniform scale(~2unit)。`FromAssimp`はprobe検証済みの**transpose版**(column→row)を移植(非transpose版だと実測で形状がずれる)
- `AnimationController.h/.cpp` — 再生制御: `SetMesh/SetClip(idx,restart)/Play/Pause/Stop/SetSpeed/SetLoop/SetTime(sec)/Advance(dt)/Update(dt)/Palette()`(paletteキャッシュ、mutable)。loop=wrap、非loop=停止+clamp
- `SkinnedRenderer.h/.cpp` — skinned描画層(単体)。頂点チェーン固定: `raw * palette(4骨blend) * mesh-fit * model * viewProj`(**fitはpalette直後**、callerのmodelはpalette/fit後。`XMVector4Transform`でclip.w=z_view)。shader=CPUスキニング済みclip passthrough+COLOR、CB=b0{lightDir,baseColor}(per-draw DYNAMIC)。`Draw(handle, palette, model, color, view, proj)`。`SetDebugColorByBone`で骨hue可視化
- `GameSceneObject.h` — `EObjectKind{Static,Skinned}`+`skinHandle`+`const AnimationController* anim`追加。skinned時は`fit`不使用(fitはレイヤー内)
- `GameRender::DrawScene` — header inline→cpp、`kind`で分岐(Skinned→`SkinnedRenderer::Draw(anim->Palette(), transform.BuildMatrix(), …)`、anim=null→bind pose)
### probe切り替え(RenderProbe.cpp)
- 旧probe内蔵skinned実装(MAX_BONES/SkinVertex/CBDataSkin/FromAssimp(Raw)/Joint/FlattenNodes/LerpVec3/SampleAnim + VB/ib/shader生成、計~290行)削除 → `RunDx11SkinProbe`は`SkinnedMesh`+`AnimationController`+`SkinnedRenderer`経由へ。**診断・メトリクス・PNG/PASSゲートのみprobeに残す**(draw実装の複製なし)
- 新ブロック: `CTL_CHECK`(数値)— speed1.0(+0.5) / speed2.0(+1.0) / loop wrap / pause凍結 / clip select 全項=1。`duration=`/pose metrics/SILHOUETTE/`SKIN_PROBE PASS`ゲートは従来形式維持
- 残存em dash(U+2014×5)をASCII化(C4819解消)
### --dx11-game接続
- Player1 skinned配置(handle=1, verts=13608, bones=40, clips=1)、`GameSceneObject kind=Skinned`@pos(0,0.05,-1.1) rotY35、`playerAnim.Update(1/60)`、speed0.35、loop。PASSゲート: `scene.size()==5 && skinHandle!=0 && animTime>0`
### 検証(数値+画像)
- `--dx11-skin-probe`: **SKIN_PROBE PASS**。regression anchors旧値と完全一致: poseA bbox=54x42 / poseB bbox=64x36 / centroidMove=5.4px / coverage=1304。`wn=13608 wbad=0`。CTL_CHECK全項=1。画像3枚(a/b/bones)旧と同一形状
- `--dx11-game`: **DX11_GAME_SCENE PASS**。anim360 t=2.106(=6s*0.35)→anim900 t=0.923(**dur2.167 wrap=loop動作**)playing=1。f360/f900スクショでplayerポーズ変化目視(脚の伸び/縮み)、静的obj(0-2)座標不変=既存経路影響なし、粒子+imgui正常
- `--dx11-loop`: **DX11_LIVE PASS**
### 修正バグ2件(このステップ内)
- SkinnedRenderer VB `stride=40`ハードコード → `sizeof(ClipVertex)`=48(XMFLOAT4の16byte align)+XMFLOAT4(XMFLOAT4+XMFLOAT3+XMFLOAT4=48)。40だと頂点ズレで全画面カバレッジ(初回実行のbbox158x119がこれ)
- CTL loop testでspeed=2.0残留(+0.4でwrap)+`dur*0.9+0.2`がdur未満 → speed1.0復元+`dur*0.98`に修正後、expect一致

## 2026-12-08 (night2) — skin probe 全頂点診断 — 結論: **スケール異常は誤診(実描画は正常)**、診断系を強化
### 診断結果(数値)
- 全頂点統計(`--dx11-skin-probe` 内CPUパス, nv=13608): rawSpan=23049.9、head1500のspread=spanの21.7%(**縮退クラスタ無し**)、cluster(<1%span)=**0体**、bone0支配(w≥.999)=**0体** → 比較診断A/B/Cは**B=A=C(除外対象が存在しない)**を実測で立証
- palette適用+modelFit後の全頂点bbox=[-0.77,0.61]×[-0.76,0.43]×[-0.84,0.85](≈1.5unit・センタリング済) — palette/modelFit連鎖は**健全**
- 修正後diag FULL: `wn=13608 wbad=0 nan=0` NDC x=[-0.36,0.33] y=[-0.51,0.23]、viewz=[3.39,5.10]、clipw=viewz一致(透视w=z_view確認)
- SILHOUETTE poseA bbox=54x42 / poseB bbox=64x36、centroidMove=5.4px(アニメ変化する)、coverage=1304pxはシルエット塗りつぶし率57%として整合
- 画像: dx11_skin_a/b.png=認識可能な四足シルエット+ポーズ変化確認、dx11_skin_bones.png=bone別hueが領域連続(重み割当正常)
### 誤診の真相(従来記録の訂正)
- 「clip範囲異常縮小+遠方化」→ 誤り。(1) LH透视の圧縮曲線(z'=0.97はz_view≈3.4-5.1で**正常**、far≈98では無い)(2) 旧diagは先頭1500体のみ・coverage判定のみで、**実描画は全頂点で当初から正しかった**
- 今セッションのdiag書き換えで`proj`適用時に`view`適用を落としたtmpバグ(wbad=6273)は同セッション内修正済み(clipw=viewz一致で検証)
### 変更(すべてskin probe内の診断のみ・描画ロジック不変)
- diagサンプリング: `lim=1500` → **全頂点nv** + view-space深度(`viewz`) + WBAD/WOKチェーンdump(先頭3+3)
- `Metric`にシルエットbbox/anyPix(ad>6)追加、`SILHOUETTE`+`SKIN_PROBE PASS/FAIL`ゲート(bbox≥25x25・anyPix>500・centroidMove>2px)
- `dx11_skin_bones.png`: top-bone hue塗り分け(新semantic COLOR、ClipVertex+IL+shader拡張、通常パスはcol=1で従来と同一)
- 描画clip生成を明示的に`XMVector4Transform(p, viewProj)`へ(結果同値; 規約の可読性向上)
- 頂点処理・bone index/weight・modelFit・生FBX**すべて無変更**(原則遵守)
- 回帰: `--dx11-game` PASS(sceneObjects=4)、`--dx11-loop DX11_LIVE PASS`、particle/imgui正常

## 2026-12-08 (evening) — Stage4 第2歩: per-object transforms + skin probe調査記録
### 実装
- 新規 `src/System/Graphics/GameSceneObject.h`(ヘッダのみ): `SceneTransform`(Position/Rotation(deg, X→Y→Z)/Scale)→row-vector `S*R*T`、`GameSceneObject`(meshHandle/color/visible/fit)。`WorldMatrix() = fit * S*R*T`。エンジン`ComponentTransform`の`matrix`は訳列(基軸=行1-3, 訳=行4)が`XMFLOAT4X4`とバイト同型のため、将来ゲームオブジェクト側が本レイヤを直接駆動可能。
- `GameRender`: `DrawScene(objects, view, proj)`追加(inline)。行列規約(Transpose/CBuffer/状態)は`Draw`内に集約したまま、呼び出し側に重複なし。
- `--dx11-game`: 固定3体描画ループを**データ駆動シーン(std::vector\<GameSceneObject\>)**へリファクタ。オブジェクト0-2=同従来、**オブジェクト3=同一mesh handle(models[1]結晶)の2体目**(位置(0,0,3.2)/回転90°オフセット/スケール0.5/緑tint、yドリフト+spin+scaleパルス)。GameRender不可時は従来fallbackループ(無変更)。診断ログ`LogScene`(t0/360/900)と2枚目スナップショット追加、PASSゲートに`sceneObjects==4`。

### 検証(ビルド0エラー・実行実測)
- CPU側(ログ): 4体のwpos/rotY/scale独立。位置→画面x: obj0(-2.8)→x193、obj1(2.8)→x767、中央2体→x480(高度差でy差)。obj3のみ y -0.27→-0.49 / scale 0.60→0.47 でスクリーン移動+縮小、obj0-2のscreen座標は3フレーム通して不変(**独立性**)。
- 画像(f360/f900比較): 全4体描画・同モデル2体が別位置/別スケール(緑twinは右シアンの明瞭な小版)/回転で向きの差クレートXブレース他変化/粒子+imgui+背景正常。`DX11_GAME_SCENE PASS`(sceneObjects=4)、`--dx11-loop DX11_LIVE PASS`(回帰)。

### 調査記録(コード変更なし) — skin probeスケール不整合
- 参照: `RenderProbe.cpp:600-671`(offset/fit算出)、`:796-811`(palette)、`:863-870`(diag変換)、`:730-736`(HLSL passthrough)。数値: `dx11_skin_status.txt`。
- 1. **palette側**: `correction=inv(O0*g0)`でバインド正規化済み。`O0`行0=`0.010`(オフセット行列にcm→m=1/100単位換算内包)、`G0`はほぼ純回転。バインド時`pal0=[1,1,1,1]`、`pal13=[0.88,0.86,0.98]`→**palette自体に1/100等の大縮小は残っていない**(バインド相対で単位スケール)。
- 2. **modelFit側**: `sc=2/ext`(ext=**skinning前のsverts raw** AABB)。Player1 raw span≈23049(実アセットログ)→sc≈8.7e-5。paletteバインド≈I前提ならraw 23049→約2unitで**理論上正しい**。
- 3. **CPUスキニング後頂点(diag)**: `v*palette(b0..3)*modelFit*viewProj`、先頭1500体は`z_ndc=[0.979,0.981]`と極狭クラスタ→`z_view≈0.88`(カメラ eye(0,1.5,-4) から約0.9先!)、x NDC ±0.14→x_view≈±0.04。
- 4. **HLSL側**: passthrough(clip直接受渡し)で**変換なし**。規約バグ発生点なし。
- 5. **縮小の発生点の推定(未確定)**: 先頭1500体(骨0重み)はraw≈原点の縮退ヘルパ群と推定。それらは`palette0=I`→`modelFit`の**訳列`-center*sc`**(世界≈-c×8.7e-5、c_z≈2.3万→z≈-2.3、z_view≈0.987*(4-2.3)≈1.7〜0.9)へ**一点集合**し、観測`z=0.88, x≈±0.04`と一致。**diagの「全体が異常縮小+遠方化」は先頭1500体サBiasによる測定アーティファクトの可能性大**。実モデル本体はfit後~2unit、coverage 1304px(160x120の7%)は本体シルエットと整合的。
- **次の検証(別タスク)**: diagを全頂点/ストライドサンプリング化しfit適用後の実skinned位置のmn/mxを出力。body側頂点1個分の重み付き変換を実測。PNGの本体シルエット目視確認。**原因確定まで既存スキャンコードは変更しない**(今回遵守)。

## 2026-12-08 (night) — Stage4 第1歩: GameRender 描画シーム
- 新規 `src/System/Graphics/GameRender.h/.cpp`: FBXロード(Assimp+ノード変換)とインスタンス描画(`Draw(handle, model, color, view, proj)`)。**行列規約をシーム内にカプセル化**(呼び出し側はrow-vectorのまま、CBufferへは内部Transpose+DYNAMIC Map/Unmap、状態は内部rs/layout)。
- `--dx11-game` メインループの3体描画をGameRender経由へ切替(fallback=従来probe描画を保持)。diagブロックは診断用に従来shaderのまま。
- 初回handleが0=無効判定と衝突していたオフバイエラーを発見・修正(Init時にslot0予約、handle 1-origin)。
- 検証: GameRender handle 1/2/3 割当、`DX11_GAME_SCENE PASS`、スクリーンショット=従来パスと視覚一致(左crate/中央halo/右cyan crystal+particle+imgui)。

## 2026-12-08 (late) — probe行列規約の統一 + skin probe別バグ切り分け
### 修正
- `RenderProbe.cpp`: HLSL cbuffer参照がCPU送信行列の転置(Mᵀ)と判明した問題(前日確定)を全probeへ展開適用。`XMMatrixTranspose()`適用箇所:
  - renderer static probe (`--renderer-probe`)
  - dx11 model loop (`--dx11-model-loop`)
  - iso probe (`--dx11-isolate`)
  - (game scene diag/main は前日適用済み / `Particle.cpp` viewProj も前日適用済み)
- 変更しない: texture/pbr probe(行列不使用・生NDC)、skin probe(HLSL passthrough・CPU変換はrow-vector正しく規約不一致なし)。機械的追加を避けるため全箇所の`mul()`引数順を先に確認。

### 検証(修正前後画像比較)
- `--renderer-probe`: RENDERER_CORE PASS(回帰なし)
- `--dx11-model-loop`: 修正前=全画面シート/巨大化 → 修正後=中央に結晶形状正常+粒子/imgui正常 (DX11_MODEL_LIVE PASS)
- `--dx11-isolate`: 修正前=全面オレンジシート → 修正後=crate/crystal/halo とも形状正常(結晶スパイク、箱正面、リング)
- `--dx11-game`: modelsLoaded=3/3、PASS、visual回帰なし(左crate/中央halo/右cyan crystal+粒子+imgui)
- `--dx11-loop` / `--imgui-probe`: PASS(無変更だが回帰確認)

### 別タスクとして記録(今回未修正・既存bug)
- skin probe: 修正前コントロールから再現する形状異常。diagでclip変換後範囲が異常縮小/遠方化 → palette/modelFit間のスケール不整合(transpose無関係)。CPUスキニング`XMVector3Transform`経路は規約正しい。headless coverage判定は弱検証で誤検知していた。次タスク: 別建てでスケール調査。

## 2026-12-08 (day) — `--dx11-game` 巨大スラブ問題解決
- 原因: HLSL cbufferがCPU(row-vector row-major)送信行列を転置参照。VS出力プローブ(`_m03`が`_m41`を読む)で確定。
- 修正: game scene CBストア(2箇所)+ Particle.cpp viewProj に `XMMatrixTranspose` 適用、cbufferをDYNAMIC+Map/Unmap化。
- 検証: 手構築キューブA/Bテスト→実メッシュ3体+particle+imgui全正常描画、`DX11_GAME_SCENE PASS`。
- 一時デバッグコード(posmap/キューブ置換/model1制限/readback等)削除、単独diag(`game_diag_r3_*.png`)とscreenAABBログは保持。
- PROGRESS.md 作成。
