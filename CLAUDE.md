# CLAUDE.md

## プロジェクト
- C++ と DXライブラリで作る「ポイッターズポイント」のゲーム(チーム制作)。
- ゲーム本体は `BaseProject2026_0711_end/src/Game`。エンジン側は `BaseProject2026_0711_end/src/System`。
- 描画のしくみと守ることは `BaseProject2026_0711_end/RENDER_NOTES.md`。描画を変える前に読む。
- 設計方針とコーディング規約は `BaseProject2026_0711_end/project-rules.md`。コードを書く前に読む。

## 変更してはいけないもの
NPC の挙動は別メンバーの担当。次のファイルは変更しない。
- `BaseProject2026_0711_end/src/Game/PoyPoy_NPC.cpp` / `.h`
- `BaseProject2026_0711_end/src/Game/Component/ComponentNpcWander.cpp` / `.h`

`project-rules.md` の「規約違反は触るついでに直す」も、これらのファイルには適用しない。

## CHANGELOG.md と PROGRESS.md
長いので全文を読まない。キーワードや日付で検索し、該当箇所だけ読む。1行が非常に長い箇所があるので、検索結果の出力量にも注意する。

## Git
- コミットとプッシュは、ユーザーに頼まれたときだけ行う。
- ブランチ名とコミット名はルートの `README.md` のルールに従う。
  - ブランチ: `feature/develop/#taskid_task_name`(例: `feature/develop/#a00001_player_throw`)
  - コミット: 先頭に名前を入れる(例: `里/～～～を変更。`)

## ビルド
PowerShell で `BaseProject2026_0711_end` に移動して実行する。

```powershell
& ".\@build.cmd" Debug    # または Release
```

成功すると `Build successful.` と表示される。`.build` 内は生成物なので編集しない。

## 描画の変更を確認するとき
過去に、光の向きやテクスチャの上下が間違ったまま「検証済み」とされていたため、次を守る。
1. 正しいと分かっている見本(MV1版の `--no-native-models --no-native-skinned` や Unity)と並べた画像で判定する。平均の明るさやエラー0を合格の根拠にしない。
2. 効くはずの値を0倍と5倍にする。変化がなければ壊れていると考え、別の値で補わない。
3. 合格を出す前に「間違っているなら何が見えるはずか」を書き、それを探す。
4. 原因の断定には、直すと消え、戻すと再発する確認が必要。「減った」は未解決とする。
5. ドライバや外部のせいにする前に、自分のコードの配列順、範囲、座標の向きを確認する。
6. 最終判定は、作業したAIとは別のAIか人が、記録を読む前に画面を見て行う。
