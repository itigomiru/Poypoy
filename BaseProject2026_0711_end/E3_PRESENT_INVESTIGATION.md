# E3_PRESENT_INVESTIGATION — ToneMapping native blit × native debug layer 併用時のpresent黒故障

最終更新: 2026-12-09 (night9) — 調査終了・**凍結確定**(ユーザー正式承認)。本文件は記録の正本。

## 1. 対象と状態

- `src/System/Graphics/Tonemap.h/.cpp` = ToneMapping blitのnative化seam(`--native-tonemap`、既定OFF)
- `src/System/Graphics/DebugDraw3D.h/.cpp` = 3Dデバッグ描画のnative化seam(`--native-dbgdraw`、既定OFF)
- **単体では両方PASS**。両方を同一フレームで有効化すると**ゲームシーン全体が黒**、imgui UIは表示される。

## 2. 最終判定(確定記録)

| 構成 | 結果 | 備考 |
|---|---|---|
| m1 既定(両OFF) | **PASS** | 全表示正常 |
| m2 `--native-tonemap` 単独 | **PASS** | 旧blitとほぼピクセル一致(単体検証) |
| m3 `--native-dbgdraw` 単独 | **PASS** | シーン+旧blit正常 |
| m4 両ON | **既知問題・凍結** | シーン黒、imgui表示、ロジック進行 |
| m4 + `--e3-gc` | 画面**全体緑** | blit先の書き込み先=present面であることの証明(診断) |
| m4 + `--e3-flushlate` | 画面黒+imgui消失 | blit後のnative書き込みもpresent機構を壊す |

両フラグとも**既定OFFを維持**。`--e3-gc`/`--e3-flushlate`を含め全診断probeはソースから除去済み(本文件+`E3_EVIDENCE/`が記録)。

## 3. 確定事実(実測のみ。推測含まず)

1. **blitの書き込み先はpresentされる面そのもの**。`--e3-gc`診断(blit Draw直後にdstを不透明緑でClearRenderTarget)で画面全体が緑になった。→「書き込み先が無効なミラー面」という仮説は**棄損**。
2. **blit draw時点のOM/DS状態は、正常なm2と黒なm4で同一**。flip直前(pre_flip)の記録で ds en=0 func=2 wmask=1 / rt0=bb / `ScreenFlip()`返り値=0(両者共通)。→「native描画がflip時までdepth stateを漏らす」仮説は**棄損**(DebugDraw3D.cpp内の旧「ROOT CAUSE verified」記述は誤りとして訂正済み)。
3. **backbufferテクスチャの同一性と安定性**。エンジン`GetBackBuffer()->d3dResource()` == DxLib `GetUseDirect3D11BackBufferTexture2D()`(同一オブジェクト)。95フレームにわたりflip間でポインタ不動。ビューは2つ(エンジン側RTVとDxLib側RTV)あるが同一テクスチャへの view。→「backbuffer再作成」仮説は**棄損**。night8記録の「eng bb readback=一様0x80=present面は別」は**本測定により差し替え済み**(0x80は読みタイミング問題)。
4. **フレーム内readbackは診断者自身により汚染される**。staging Map(ブロッキング同期)+dump前のOM unbindで、DxLibの遅延実行順が変わり、**同一箇所でもrun/flagごとにreadback結果が異なる**ことが複数回実測された。後続probeではOM捕捉→復元をdump writer内に入れて汚染を低減した。→**フレーム中間readback(特にHDR/BBのblit直前/直後比較)は単独の確定根拠にしない**。
5. imgui単独起因ではない(imgui無効化m4でもシーン黒。前セッション実測)。
6. Flushのnative `Draw()`有無/DSV有無/state only等の**変種4+種(m2/m3で有効な手順のon/off全組合せ)すべてで黒再現**(night8)。単一レイヤーの状態回復手順の追加/削除では解決しない。
7. `--e3-flushlate`(blit+imgui後へのdebug flush遅延)は**黒+imgui消失**。E2の設計メモ「blit後backbufferへのnative書き込みはpresent機構を壊す」を裏付ける。

## 4. 仮説(未確定。**事実と区別**。内部ソース未確認のため断定不可)

- **主要候補**: DxLibのflip/present経路は内部の遅延コピー/オフスクリーン機構を持ち、同一フレーム内で「native debug pass(native Draw+Refresh)」と「native blit」の両方が走ると、blitがHDRを**DxLib側の内部scene転送の完了より先に**サンプルする(順序の競合)。**未確認**。
- 副候補: native debug passがDxLib内部の「shaderへのテクスチャ設定」等の状態slotに変化を残し、次のエンジン描画のHDR書き込みが黒になる。**未確認**。いずれもDxLib内部機構の直接観測なしには区別できない。

## 5. 却下した仮説の一覧(根拠付き)

| 仮説 | 棄損根拠 |
|---|---|
| flip時depth-state漏泄 | pre_flip状態がm2/m4で同一(事実2) |
| DSVバインド漏泄/不整合 | probe(DSV unbind/無DSV描画)で黒再現(事実6) |
| backbufferの再作成/ラッパーとpresent面の別物 | bbテクスチャ同一・安定(事実3)、gcで書込み到達(事実1) |
| imguiがDestroyする | imgui無効でも黒(事実5) |
| DebugDraw3Dのnative rasterizationが本質 | Draw 0顶点でも黒(事実6) |
| HDRソース自体が常時不正 | m4単体blit(m2)で正常、gcで書き込み先生存 |

## 6. 凍結の理由と再開条件

- 観測手段の限界: DxLibのpresent/coexist内部機構はブラックボックスで、上記候補を切り分けるには **DxLibソースまたはベンダー情報、あるいはDX11実行時詳細(inspectable)環境**が必要。追加のreadback probeは事実に近いほど自己汚染が顕在化(事実4)。
- 単独で成立する機能(native tonemap単体/native debug単体)と未解決の組み合わせ問題を分離し、**既定OFFのまま凍結**、E4以降へ前進する判断が承認された(2026-12-09)。
- 再開条件: DxLib内部のflip/present経路が確認できる情報源が得られたとき。その場合、本文件§4の候補順に検証する。

## 7. 将来の改善候補(未実装。記録のみ)

- **順序の再構成案**: ToneMapping blit(旧またはnative)の**後に最終ターゲットへdebug layerを描く**。`--e3-flushlate`の失敗(black+imgui消失)から、単純な遅延ではpresent機構に干渉するため、imgui/presentとの順序規約ごと設計し直す必要がある。native debugのdepthテスト整合(HDR深度との整合)の再設計も伴う。
- 別案: blitをnativeにせず旧`CopyToRenderTarget`のままdebug layerのみnative化(=現状の既定に最も近い安全解)。

## 8. 保持証拠(`E3_EVIDENCE/`)

- `after_m1.png` / `after_m2.png` / `after_m3.png` — probe除去後の単体動作PASS確認(2026-12-09)
- `flip_m2_a.png` / `flip_m4_a.png` — 正常(m2)と黒(m4)のbb readback対照(同一frame、前セッション)
- `gc_m4.png` — m4+緑clear=画面全体緑(書き込み先=present面の決定的診断)
- `fl_m4.png` — m4+flushlate=黒+imgui消失
- `e3_state.log` / `e3_state_m2.log` / `e3_state_m3.log` / `e3_state_m4.log` — OM/DS状態+IDS(`bb_raw==dx_bb_tex`等)。pre_flip比較=事実2の根拠
- `e3_dump_hdr_pre/post*.bmp`, `e3_dump_bb.bmp`, `e3_hdr_*.bmp`, `e3_bb_300*.bmp`, `e3_dump_flip_*.bmp`, `flipm2_/flipm4_*` — フレーム内readback生データ(注意: §3.4より、フレーム中間readbackは**診断汚染込み**で解釈すること)
- 対応PNGは上記bmpの一部のみ(命名にrun跨ぎの混入あり。**bmpが正本**)。

## 9. 関連

- CHANGELOG 2026-12-09 (night8)=初回実装とblack MODE初報(night8の測定の一部はnight9により差し替え済み: §3.3)、**night9=本凍結**
- `RENDER_MIGRATION_PLAN.md` §6 E3結果欄(凍結へ更新)
- `Tonemap.cpp` / `DebugDraw3D.cpp` のSTATEコメント(本文件と整合済み)

## 10. 追記(night10、E4作業中の副次観察・深掘りせず)

E4-A(`--native-models`)検証時に、**E3凍結系列の新しい再現ケース**を収集(証跡=`E4_EVIDENCE/`、いずれもInGame=SPACE後4秒):

1. **`--native-dbgdraw`単体=InGame全面黒**(`e4_nd_final.png`)。Titleは正常(E3夜after_m3)。E2夜(E2変更時点)の報告ではInGame grid/capsule表示=PASSだった↔**現状不一致**。回帰の導入夜はnight8-9のいずれか(未特定)。
2. **`--native-tonemap --native-dbgdraw`=InGame黒**(`e4_nt_nd_ingame.png`)=既知m4と同型(Titleに留まらずInGameでも再現)。
3. **`--native-dbgdraw --native-models`および三者同時=シーン(地形+結晶+キャラ)は描画されるがdebug layerの線が全面欠落**(`e4_nd_nm_final.png`/`e4_all3_ingame.png`)。native debug線がHDRに入っていない(またはblit/present競合で消滅)。**追加されたnative model pass(シーン後RenderVertex+native draw+Refresh)がpresent競合を「シーン側のみ救い、debug線だけ落としている」ように見える**。
4. 対照: 回帰側は全て正常=既定(全OFF)/`--native-tonemap`単体InGame(`e4_nt_final.png`)/`--native-models`単体/`--native-tonemap --native-models`。

### 解釈(仮説段階・断定不可)
- **E4導入コードが起因である可能性は低い**: ケース1/2は`--native-models` OFF=NativeModelRegistry完全不活性(ComponentModelのnative_mesh_=0、DrawPass即return)でも発生。night9 cleanup以降のDxLib遅延実行順序問題(§4仮説と同系列)が疑わしい。
- 「debug layerのnative Drawとblitの同フレーム共存が不可」というnight9制約は**さらに範囲が広い可能性がある**: debug layer単体+高密度3Dシーン(InGame)でも破綻。Title(低密度)でのみ成立。→**「debug layer nativeは高密度シーンでは現状不使用推奨」と運用を格上げ**。
- ケース3の「モデルpassでシーンだけが救われる」事実は、**DxLibの遅延cop/presentがフレーム内の追加native操作に依存して順序を変える**ことの傍証として有价值(凍結方針により測定のみ・解析せず)。

### 再開条件(更新)
- night9の条件(DxLib present内部機構の情報源)に加え、**ケース1(単体InGame黒)が回帰したnight8→night9差分の特定**が現実的な入口として候補。ただし実施は情報源入手/ユーザー要請時。
