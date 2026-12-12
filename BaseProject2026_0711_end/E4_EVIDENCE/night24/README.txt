E4 Crystal PBR 暗さ 原因調査 — night24 (2026-12-11)
目的: night23のPBR平均輝度≈Lambert半分の原因をコード+既存機能で特定。コード/シェーダー/マテリアル/アセット/フラグ既定/E3/E6/工程番号 変更なし・commit/pushなし。

== 実描画経路 (SystemMain.cpp) ==
1) NativeModelRegistry::DrawPass(texture_hdr_) [SystemMain.cpp:570] → GameRender::DrawPbr / DrawMaterial
   - 描画先=texture_hdr_ = R16G16B16A16_FLOAT [SystemMain.cpp:367], 深度=GetDepthStencil(), 不透明=g_bs, 半透明=SRC_ALPHA g_bsAlpha
   - usePbr = g_pbr && HasPbrPS() [NativeModelRegistry.cpp:490]。同一RT/深度/ブレンド/ビュー、差はPSのみ
2) SetRenderTarget(GetBackBuffer()) [SystemMain.cpp:589]  // R8G8B8A8_UNORM [Render.h:90]
3) 現HDR→backbuffer [SystemMain.cpp:592-593]: Tonemap::Blit(既定=false)→フォールバックで
   CopyToRenderTarget(GetBackBuffer(), texture_hdr_, *shader_ps_tonemapping_)  // shader=data/Shader/ps_tonemapping [SystemMain.cpp:370]
4) DxLib ScreenFlipで表示
→ **両経路(Lambert/PBR)が同一のHDR→backbuffer passthroughを経由**。差はGameRender PSのみ。

== Tonemap実態 (確定) ==
- ps_tonemapping.fx: ACESFilm呼び出しは**コメントアウト(:28)**, sRGB `pow(1/2.2)`も**コメントアウト(:31)**。
  `output.color0_ = color;` のみ=**linear値のそのままのpassthrough(トーンカーブ無し, ガンマ無し)**。
  → linear [0,1] をガンマ非補正でR8G8B8A8に焼くため全体に暗い(共有, 差分要因ではない)。
- Tonemap.cpp(--native-tonemap, 既定OFF)はPS=`DiffuseTexture.Sample(...)`のみ(=passthrough, Reinhardなし)。E3でcombo黒/既定OFF維持。
- probe PBR PS(RenderProbe.cpp:1366-1368): `c=(diffuse/PI+spec)*NdL*lightColor + ambient*baseCol; c=c/(1.0+c); return pow(saturate(c),0.4545)`
  = **Reinhard + gamma をシェーダ内で適用**。probeが明るくgameが暗い理由はこの2段がgameに無いこと。

== 差分: Lambert vs PBR PS (GameRender.cpp) ==
- Lambert kPsMatCode(:90): `c = tint*(0.32 + 0.60*NdL) + rim*0.25; return c+emissive`。/PI無し, 白色rim加算, エミッシブ同加算。
- PBR  kPsPbrCode(:129): `c = (baseCol/PI*(1-metal) + spec)*NdL*material.w + baseCol*material.z; return c+emissive`。
  material.w=lightIntensity=4.0, material.z=ambient=0.35 [NativeModelRegistry.cpp:122-127]。/PI, 濃色ambientのみ, rim無し, GGX spec, emissive同加算。

== 感度計測(既存 --native-pbr-* override, Release, 同一撮り, center meanLum) ==
  L(Lambert)         102.8
  P0(amb.35 light4)    51.0   <- night23再現
  P8(light=8, directx2) 52.4   (+1.4のみ: 直接光はほぼ効かず)
  PA(amb=0.70, ambientx2) 91.1  (Lambertにほぼ追いつく)
  P8A(amb.70 light8)     91.1   (light追加分≈0)
  画像: sens_L.png sens_P0.png sens_P8.png sens_PA.png sens_P8A.png
所見(実測分離): **暗さの主因は ambient項 `baseCol*0.35`**。直接光/`/PI`は主因ではない(light×2で+1.4のみ)。Lambertの明るさ基準は`0.32+0.60*NdL + 白rim0.25`で, PBRの濃色ambientのみ+多くのfacetがトップダウン/固定lightDirでNdL≈0のため直接/_specがほぼ0 → PBR基盤輝度がLambertの約半分。white rim除去が彩度増加(PBRが濃い)とも整合。

== 原因分類 ==
- 確定: game HDR→backbufferはガンマ/トーンカーブ無しpassthrough(psx_tonemapping.fxのACES/ガンマ commented out)。probeのみReinhard+gamma。Lambert/PBR共有ゆえ差分要因ではない。
- 有力(実測): PBR<Lambertの主因=PBRのambientスカラー(0.35)がLambert実効基準より低い。PA(amb×2)でLambert接近, P8(light×2)は無効。rim無しも寄与。
- 仮説: amb=0.70でも91<103の残差~12=rim+面毎direct+クリップ/エミッシブ床。per-pixel readbackフックがないと内訳確定不可(新規フック禁止)。

== 修正候補比較(今回未着手) ==
A. PBRシェーダで出力調整(例:/PI除く・ambient倍・擬rim追加) …影響=PBR物体のみ, 低コスト, 副作用=PBR物理性の崩れ。ただしprobe parityは得られない。
B. HDR→backbuffer変換でガンマ/ACES適用(ps_tonemapping.fxのコメントを有効化) …影響=**ゲーム全体(全レガシーDxLib描画+Lambert+PBR)**, 高画質化し得るが既存ルックを全量変換, 高リスク。E3/E0でpassthrough固定した経緯(レガシーpixel-identical)と衝突。PBR単独修正には不適。
C. Exposure/Ambient/LightIntensity調整(既存 --native-pbr-amb=) …影響=PBRのみ, 低コスト, 副作用=コントラスト低下(床を平面上げる)。PAで実測効(91)。だがこれは"レガシーLambert相当への合わせ込み"であってPBR物理としては床盛増。
D. 現状維持 …PBR既定OFFのまま。品質判断は既定ON評価で別途。
推奨(調査段階): **PBR単独ならC(既存ambient)で目視合わせが最小**, ただし"正解の明るさ"はトーン/露光方針(E6/E3のガンマpassthrough)を決めないと定まらない。本来のHDRルックはB(ガンマ+ACES)だがblast radius全量。Aはprobe parity目的なら妥当だがgame全体整合に非対応。→ 明るさ問題は**Native DX11全体のHDR出力/ガンマ方針(E6/E3側)**の話で, PBRだけのバグではない。PBR側はambient=0.35はLambert合わせの妥協値。

== Normal Map対応との順序 ==
Normal map(tangent/TBN, NativeTextureCacheでNORMALS読込, PSでサンプリング)は"面の微細感"改善で, 明るさ問題とは独立。順序: (1)明るさ方針(上記A/B/C)を先に決める→(2)Normal map接続, が安全(明るさ未解決でnormalを足すと影がさらに暗く見えて錯覚する)。逆にnormalは暗さ非依存なので明るさとは別taskで並行可。

git確認: data/Game.ini は撮影/計測中一時GUIEditor/ShowGrid/ShowFPS=False→原値復元(git diff空)。ソース/シェーダー/アセット/マテリアル/フラグ既定の変更なし。新規=night24/(sens画像+このREADME)。commit/pushなし。
