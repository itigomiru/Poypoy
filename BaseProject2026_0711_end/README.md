# BaseProject2026
## 概要
### BaseProjectとは？
DXライブラリを使用して3Dゲーム開発をするためのプロジェクトです。<br />

## 使用環境
- OS: Windows10, Windows11
- IDE: VisualStudio2022 / VisualStudio2026

## 使い方
### プロジェクトの起動方法:

「＠open.cmd」ファイルをダブルクリックしてください。<br />
自動的にVisualStudio2022でプロジェクトが開きます。<br />

### サードパーティライブラリ(Assimp)の準備
Assimp(FBX ローダー)は vcpkg 経由で導入します。<br />
`C:\school\tools\vcpkg` に未導入のPCでも、ビルド時に自動で clone → bootstrap → `vcpkg install assimp:x64-windows` が行われます(初回のみ数分〜十数分)。<br />
導入済み(PC)では何も行われません。ロケーションを変えたい場合は環境変数 `VCPKG_ROOT` で上書き可能です。<br />
<b>注意事項: 自動インストールには git のインストールと `C:\school` への書き込み権限が必要です</b>

### プロジェクトの終了方法

「＠cleanup.cmd」をダブルクリックしてください。<br />
自動的に不要なファイルが削除されます。<br />

### コードの評価

「＠code_metrics.cmd」をダブルクリックしてください。<br />
自動的に「src」フォルダ内のソースファイル全てが「cccc」によって評価されます。<br />

### Doxygenの作成／修正

「＠doxygen.cmd」をダブルクリックしてください。<br />
自動的に「src」フォルダ内のソースファイル全てを解析してドキュメントを作成します。<br />
<b>注意事項: Doxygen形式でのコメントの書き方をしていないとドキュメントに反映されません</b>

### コード整形

「src/.clang-format-reference」を「.clang-format」にリネームすることで自分好みのソースコードに整形が可能です。<br />
また「＠open.cmd」を使用することで自動的にこのファイルを読み込み、コードを自分好みに整形してくれます。<br />
<b>注意事項: 「＠code_format.cmd」を使うと元のコード整形に戻ります</b>
