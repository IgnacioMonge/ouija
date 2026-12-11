<div align="center">

<img src="docs/img/logo-light.svg#gh-light-mode-only" alt="OUIJA!" width="484">
<img src="docs/img/logo-dark.svg#gh-dark-mode-only" alt="OUIJA!" width="484">

<br><br>

**ZX Spectrum のためのインスタントメッセンジャー。**<br>
Spectranext カートリッジで、ロビー、リアルタイムの在席状況、個別チャットを使えます。<br>
ピアツーピア。アカウント不要。自前のサーバーを動かす必要もありません。

[English](README.md) · [Español](README.es.md) · [Français](README.fr.md) · [Deutsch](README.de.md) · [Polski](README.pl.md) · [简体中文](README.zh-CN.md) · **日本語**

<sub>`1.0.0` &nbsp;·&nbsp; ZX Spectrum + Spectranext &nbsp;·&nbsp; GPL-2.0-only</sub>

<br>

<img src="docs/img/hero.gif" alt="OUIJA! のチャット。メッセージを入力して送信し、受信確認が付き、返信が届く" width="768">

</div>

<br>

OUIJA! は、Spectrum がこれまで持たなかったインスタントメッセンジャーです。90 年代末のバディリストの雰囲気を 48K に収めました。テープファイルを 1 つ読み込むと、同じことをした全員がいるロビーに入ります。誰がいるかを見て、相手にチャットを申し込み、12 件の会話を同時に進められます。

[Spectranext](https://docs.spectranext.net) カートリッジが Wi-Fi と TLS を担います。それ以外のすべて、HTTP パーサーから最後の 1 ピクセルまでが Z80 上で動きます。

<div align="center">

[ツアー](#ツアー) &nbsp;·&nbsp; [クイックスタート](#クイックスタート) &nbsp;·&nbsp; [操作方法](#操作方法) &nbsp;·&nbsp; [更新内容](#更新内容) &nbsp;·&nbsp; [仕組み](#仕組み) &nbsp;·&nbsp; [ビルド](#ソースからビルド) &nbsp;·&nbsp; [クレジット](#クレジット)

</div>

## 概要

<table>
<tr>
<td width="33%" valign="top"><b>128 件の連絡先</b><br>1 つのロビーを、リクエスト、接続中、お気に入り、その他全員、ブロックに分けて表示します。</td>
<td width="33%" valign="top"><b>同時に 12 チャット</b><br>それぞれが下書き、カーソル、128 行の履歴を保持します。</td>
<td width="33%" valign="top"><b>同意が先</b><br>あなたが Y を押すまで、誰もあなたとのチャットを開けません。</td>
</tr>
<tr>
<td valign="top"><b>在席状況</b><br>オンライン、離席中、取り込み中を、色だけでなく形でも示します。</td>
<td valign="top"><b>4 つのテーマ</b><br>その場で切り替えられます。変わるのは色だけです。</td>
<td valign="top"><b>ホスティング不要</b><br>Spectranext の公開 MATCH サービスが相手を見つけます。メッセージは 2 台のマシン間で直接やり取りされます。</td>
</tr>
</table>

## ツアー

<table>
<tr>
<td width="528"><img src="docs/img/startup.gif" alt="ネオンのロゴがちらつきながら点灯し、続いてウェルカムカードが 3 つの接続ステップを順に進む" width="512"></td>
<td valign="middle"><b>電源を入れて参加</b><br><br>プログラムの読み込み中、ロゴはネオンサインのようにちらつきながら点灯します。あとは 3 ステップで参加できます。カートリッジが自身を名乗り、公開アドレスを調べ、ロビーに参加します。<br><br>登録は一切不要です。あなたの ID は、カートリッジのシリアル番号と、あなたが付けた名前です。</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>動き続けるロビー</b><br><br>読んだり入力したりしている間にも、人が現れ、在席状況を変え、去っていきます。オフラインのお気に入りは、最後に確認された表示名を保持します。Spectrum の電源を切って OUIJA! を読み込み直した後でも同じです。<br><br>緑はオンライン、半円は離席中、横棒の入った円は取り込み中、中空のリングはオフラインです。角の点はお気に入り、封筒は未読メッセージ、バツ印はブロックした連絡先を示します。</td>
<td width="528"><img src="docs/img/lobby.png" alt="ロビーとブロックのグループまでスクロールした連絡先リスト" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/request.png" alt="Iris からのチャットリクエストが Y か N を待っている" width="512"></td>
<td valign="middle"><b>招かれていない相手は話しかけられない</b><br><br>知らない人はあなたにメッセージを送れません。相手がリクエストすると、その名前が <code>!</code> 付きでリストの先頭に上がり、あなたは <kbd>Y</kbd> か <kbd>N</kbd> で答えます。<br><br>相手側には必ず結果が伝わります。承諾、拒否、または 1 分たっても応答なし、のいずれかです。</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>覚えているチャット</b><br><br>入力途中のチャットを離れ、別の人に返信してから戻っても、下書き、カーソル、読んでいた行はそのまま残っています。<br><br>各メッセージにはその結果が表示されます。<code>∧</code> は送信中、<code>&gt;</code> は配信済み、<code>!</code> は失敗で、失敗したメッセージはエディターに戻ります。</td>
<td width="528"><img src="docs/img/chat.png" alt="Felissa とのチャットを開き、エディターに下書きがある" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/scroll.gif" alt="チャット履歴を上下にスクロールしている" width="512"></td>
<td valign="middle"><b>128 行さかのぼれる</b><br><br>矢印キーで、開いているチャットの履歴をスクロールします。スクロール中は、枠の 4 つの点が現在位置を示します。<br><br><kbd>CAPS SHIFT</kbd>+<kbd>ENTER</kbd> で最新のメッセージに戻ります。</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>それ以外はすべてキー 1 つで</b><br><br><kbd>EDIT</kbd> で最下行にメニューが開きます。自分の在席状況、選択中の連絡先、表示、テーマ、設定、ヘルプがあります。<br><br>呼び出すまでは邪魔になりません。</td>
<td width="528"><img src="docs/img/menu.png" alt="USER グループで開いた下部メニュー。ADDFAV が表示されている" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/config-settings.png" alt="CONFIG の設定タブ" width="512"></td>
<td valign="middle"><b>設定</b><br><br>タイムゾーン、テーマ、起動時の在席状況、連絡先フィルターはセッション中に適用されます。<code>NAME</code> でロビーに表示される名前を設定します。起動時のアニメーションを省くには、<code>LOGO</code> を <code>OFF</code> にして <code>SAVE</code> を選びます。</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>サウンド</b><br><br>接続時、チャットリクエスト、お気に入りのオンライン化、新着メッセージで、ビーパーが短く鳴ります。まとめてオフにも、個別にオフにもできます。</td>
<td width="528"><img src="docs/img/config-sounds.png" alt="CONFIG のサウンドタブ" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/config-friends.png" alt="CONFIG の保存済みフレンドタブ" width="512"></td>
<td valign="middle"><b>フレンドとブロック</b><br><br>それぞれ最大 32 件。カートリッジに保存され、ロビーにいなくても 1 か所で管理できます。<br><br>ブロックした連絡先はバツ印付きで表示されたままになり、あなたにメッセージを送ることもチャットを申し込むこともできません。</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>ヘルプ内蔵</b><br><br>必要なキーは、マシン上でメニューを 1 つ開けば確認できます。</td>
<td width="528"><img src="docs/img/help.png" alt="主なキーを一覧表示する HELP パネル" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/about.png" alt="バージョン、クレジット、ライセンス、リポジトリのアドレスを表示する ABOUT パネル" width="512"></td>
<td valign="middle"><b>About</b><br><br>バージョン、クレジット、ライセンス、そしてこのリポジトリのアドレス。</td>
</tr>
</table>

### テーマ

<div align="center">

<img src="docs/img/themes.png" alt="1 つの画面を 4 本の帯に分け、帯ごとに別のテーマで表示" width="768">

<sub>1 つの画面、4 つのパレット。<b>SPCTNX</b>、<b>TERMNL</b>、<b>COMNDR</b>、<b>ALTOX</b>。</sub>

<br><br>

<img src="docs/img/themes.gif" alt="同じチャットが 4 つのテーマを順に切り替わる" width="512">

</div>

## クイックスタート

**必要なもの**

- Wi-Fi に接続設定済みの Spectranext カートリッジを挿した ZX Spectrum 48K、128K、+2、+3 のいずれか。カートリッジはどの機種も 48K モードで起動し、OUIJA! に必要なのはそれだけです。
- MATCH ID を持つファームウェア。基準は `1.4-5217bab9` です。
- ほかには何も要りません。カートリッジが Web から OUIJA! を読み込みます。`OuijaZX.tap` は[最新リリース](https://github.com/IgnacioMonge/ouija/releases/latest)のページにもあり、[自分でビルドする](#ソースからビルド)こともできます。

**読み込む**

Spectranext のメニューで **Load Resource URL** を選び、次のいずれかのアドレスを入力します。

- `https://ignaciomonge.github.io/ouija/` は何もインストールせずに、Web から直接 OUIJA! を起動します。
- `https://ignaciomonge.github.io/ouija/install/` は OUIJA! をカートリッジ自身のストレージにインストールして起動します。以後はローカルストレージから `OUIJA.ZX` を起動します。更新するときは、同じアドレスをもう一度読み込みます。

どちらの場合も、友だち、ブロック、設定、名前はカートリッジに残ります。[OUIJA! のページ](https://ignaciomonge.github.io/ouija/)にも同じ手順があります。

TAP を手作業でコピーする場合は、`OuijaZX.tap` をカートリッジ自身のストレージに置きます。Web ファイルブラウザーか `spx` ツールを使う方法が、Spectranext のドキュメントにあります。[コンピューターとの同期](https://docs.spectranext.net/development/syncing-with-computer) を参照してください。その後、Spectrum で次のように入力します。

```
%fs 0
%tapein "OuijaZX.tap"
LOAD ""
```

コンピューター上のフォルダーから読み込むこともできます。その場合は、`tnfsd` などの TNFS サーバーをそのコンピューターで動かす必要があります。[マウントの設定](https://docs.spectranext.net/tutorials/setting-up-mounts) を参照してください。

```
%mount 3,"tnfs://<コンピューターのIP>/"
%fs 3
%tapein "OuijaZX.tap"
LOAD ""
```

**ロビーでの名前を設定する**

`CONFIG > SETTINGS > NAME` を開き、<kbd>ENTER</kbd> を押します。名前を編集し (最大 12 文字)、<kbd>ENTER</kbd> で保存、<kbd>BREAK</kbd> でキャンセルします。接続したまま、OUIJA! がロビーに変更を知らせます。カートリッジ名に戻すには、欄を空にして <kbd>ENTER</kbd> を押します。

2 人の連絡先が同じ名前の場合、それぞれの行に `ALEX·0A`、`ALEX·0B` のような異なるバッジが付きます。あなたと同じ名前の連絡先にもバッジが付きます。同じバッジは、リクエストの通知やチャットのタイトルでもその連絡先に付きます。

**あいさつする**

1. 3 つの接続ステップを待ちます。ヘッダーが `ONLINE` に変わり、ロゴの下にあなたの名前が表示されます。
2. <kbd>CAPS SHIFT</kbd>+<kbd>6</kbd> / <kbd>7</kbd> で連絡先に移動し、<kbd>ENTER</kbd> を押します。初回はこれでチャットリクエストが送られます。
3. チャットが開くと、タイトルに `IGNACIO & FELISSA` のように両者の名前が表示されます。入力して <kbd>ENTER</kbd> を押します。

**起動しない場合**

| メッセージ | 対処 |
|---|---|
| `No Spectranext. Press ENTER to retry` | カートリッジが見つかりません。確認してから <kbd>ENTER</kbd> を押します。 |
| `No free SRAM. Power off and reload` | OUIJA! には、コールドスタート後にカートリッジで空いている 20 メモリページのうち 18 ページが必要です。再読み込みすると前回の読み込みのページは解放されますが、ほかのプログラムが一部を使っている場合があります。電源を入れ直し、ほかの何よりも先に読み込んでください。 |
| `Firmware has no MATCH identity` | カートリッジのファームウェアを更新します。 |
| `Saved lists unreadable; retry ONLINE` | フレンド、ブロック、設定、保存済み名はカートリッジの XFS スロット 0 (`/OUIJAZX.FAV`、`/OUIJAZX.BLK`、`/OUIJAZX.CFG`、`/OUIJAZX.NAM`、`/OZFR00.NAM`..`/OZFR1F.NAM`) に保存されています。スロット 0 が利用できるか確認するか、破損したファイルをバックアップ後に削除してから、`STATUS` > `ONLINE` を選びます。 |

## 操作方法

ゴムキーの 48K では、<kbd>EDIT</kbd> は <kbd>CAPS SHIFT</kbd>+<kbd>1</kbd>、矢印 <kbd>←</kbd> <kbd>↓</kbd> <kbd>↑</kbd> <kbd>→</kbd> は <kbd>CAPS SHIFT</kbd>+<kbd>5</kbd> <kbd>6</kbd> <kbd>7</kbd> <kbd>8</kbd>、<kbd>BREAK</kbd> は <kbd>CAPS SHIFT</kbd>+<kbd>SPACE</kbd>、<kbd>DELETE</kbd> は <kbd>CAPS SHIFT</kbd>+<kbd>0</kbd> です。以下では <kbd>CS</kbd> は <kbd>CAPS SHIFT</kbd> を表します。

| キー | 連絡先リスト | チャットエディター |
|---|---|---|
| <kbd>EDIT</kbd> | メニューを開く、閉じる | メニューを開く、閉じる |
| <kbd>↑</kbd> <kbd>↓</kbd> | 選択を移動 | チャット履歴をスクロール |
| <kbd>←</kbd> <kbd>→</kbd> | ページを上下に送る | 下書き内でカーソルを移動 |
| <kbd>ENTER</kbd> | チャットを開く、またはチャットリクエストを送る | メッセージを送信。入力欄が空なら最新のメッセージへ移動 |
| <kbd>BREAK</kbd> | | 連絡先リストに戻る |
| <kbd>DELETE</kbd> | | カーソルの前を削除 |
| <kbd>CS</kbd>+<kbd>ENTER</kbd> | | 最新のメッセージへ移動 |
| <kbd>CS</kbd>+<kbd>2</kbd> | 保留中のチャットリクエストへ移動。なければ、未読メッセージのある最後の連絡先か、前のチャットへ戻る | 同じ |
| <kbd>Y</kbd> / <kbd>N</kbd> | 選択したチャットリクエストを承諾または拒否 | |

履歴は <kbd>CS</kbd>+<kbd>3</kbd> / <kbd>4</kbd> または <kbd>SYMBOL SHIFT</kbd>+<kbd>Q</kbd> / <kbd>W</kbd> でもスクロールでき、<kbd>SYMBOL SHIFT</kbd>+<kbd>I</kbd> または <kbd>E</kbd> で最新のメッセージに戻ります。

### メニュー

<kbd>EDIT</kbd> で開きます。<kbd>←</kbd> <kbd>→</kbd> でグループを切り替え、<kbd>↑</kbd> <kbd>↓</kbd> でその操作を順に表示し、<kbd>ENTER</kbd> で表示中の操作を実行し、<kbd>EDIT</kbd> または <kbd>BREAK</kbd> で閉じます。

| グループ | 操作 |
|---|---|
| `STATUS` | `ONLINE` または `DISCNT`、`AWAY`、`BUSY` |
| `USER` | `ADDFAV` または `REMFAV`、`BLOCK` または `UNBLCK`、`FORGET`、`CLOSE`。選択中の連絡先に対して働きます。 |
| `VIEW` | `ALL`、`FAVS` |
| `THEME` | `SPCTNX`、`TERMNL`、`COMNDR`、`ALTOX` |
| `CONFIG` | 設定、サウンド、保存済みフレンド、ブロックした連絡先 |
| `INFO` | `HELP`、`ABOUT` |

`CLOSE` はチャットを解放し、その履歴と下書きを破棄します。`FORGET` はさらに連絡先をリストから削除します。`BLOCK` は連絡先を表示したまま、そのメッセージとリクエストを止めます。

## 更新内容

リリースごとにここに項目を設けます。全項目は [Keep a Changelog](https://keepachangelog.com/ja/1.1.0/) 形式の [変更履歴](CHANGELOG.md) (英語) にあります。

### 1.0.0 · 2026-12-11

最初の公開リリースです。

- **ロビーと在席状況。** 最大 128 件の連絡先を、グループ分けしてリアルタイムに更新。オンライン、離席中、取り込み中。
- **チャットリクエスト。** チャットは双方が同意したときだけ始まります。リクエストは最大 1 分待ち、必ず応答が返ります。
- **12 チャット、各 128 行。** 履歴はカートリッジのメモリに保存され、各チャットは下書きと読んでいた位置を復元します。
- **フレンドとブロック** はカートリッジに保存され、それぞれ 32 件まで。
- **自分の名前。** 最大 12 文字。CONFIG で設定し、ロビーに通知されます。チャットのタイトルには両者の名前が表示されます。
- **同名の区別。** 同じ名前の連絡先には `ALEX·0A` のようなバッジが付きます。
- **CONFIG。** タイムゾーン、起動時の在席状況、フィルター、テーマ、サウンド、起動ロゴの有無。設定を保存すると、次回の起動時にも使えます。
- **ネオンの起動画面。** クライアントの読み込み中、ロゴがちらつきながら点灯します。
- **サウンド。** 接続、リクエスト、お気に入り、メッセージをビーパーで知らせます。
- **4 つのテーマ** をその場で切り替え。
- **スクロールマーク。** 履歴の移動中、チャット枠の 4 つの点が現在位置を示します。
- **ヘルプと About** をマシン上で表示。

## 仕組み

```mermaid
flowchart LR
    A["ZX Spectrum<br/>Spectranext + OUIJA!"]
    B["ZX Spectrum<br/>Spectranext + OUIJA!"]
    M[("Spectranext MATCH<br/>公開サービス")]
    A -->|"HTTPS: ロビー、在席状況、ペアリング"| M
    B -->|"HTTPS"| M
    A <-->|"UDP: メッセージ、受信確認、キープアライブ"| B
```

各マシンは HTTPS で Spectranext の公開 MATCH サービスに自分の存在を知らせ、ほかに誰がいるかを読み取ります。誰かがチャットをリクエストすると、MATCH は (STUN で調べた) 双方の公開 IP アドレスと UDP ポートを即座に両者へ返します。これは Y/N の承諾前で、相手がブロック済みであっても同様です。一方、クライアントがチャットを開いてメッセージを受け付けるのは、あなたが Y を押した後だけです。それ以降、メッセージは UDP で一方の Spectrum から他方へ直接送られ、1 通ごとに受信確認が返ります。

OuijaZX のサーバーはありません。そのおかげで単純に保てますが、それが制約も決めています。

- **ピア間の暗号化も、検証済みの ID もありません。** MATCH は経路を取り持つだけで、認証はしません。ブロックは通常のリクエストを止めますが、シリアル番号を偽装する相手は止められず、お気に入りを装った相手は XFS 上のキャッシュ名を書き換えることができます。
- **直接の UDP 経路が必要です。** 中継はありません。同じルーターの内側にある 2 台は、ルーターが UDP ヘアピニングに対応している場合にだけ接続できます。
- **履歴はセッション中だけ残ります。** カートリッジの RAM に置かれ、電源を切るかリセットすると消えます。フレンド、ブロック、設定、保存済み名は XFS スロット 0 に保存されます。
- **オフライン用のメールボックスはありません。** 双方がオンラインである必要があります。
- **入力できるのは 118 文字** で、2 行の入力欄にまたがります。いっぱいになったら、1 文字削除して空きを作ってください。受信メッセージは最大 120 文字です。メッセージは大文字で表示され、インターフェースは英語です。

## ソースからビルド

Python 3.11、GNU make、`PATH` 上の [z88dk](https://github.com/z88dk/z88dk)、そしてコミット `7b5440e` (SDK 0.15.0) を含む [SpectraNext SDK](https://github.com/IgnacioMonge/SpectraNext) のチェックアウトが必要です。

```sh
python tools/build.py --spectranext ../SpectraNext
```

生成物は `build/OuijaZX.tap` で、カートリッジ用とエミュレーター用で同じファイルです。`--name`、`--service`、`--stun`、`--stun-port`、`--utc-offset` でカスタマイズできます。

[開発ガイド](docs/desarrollo.md) (スペイン語) では、パッチを当てた FuseX エミュレーター、キー入力不要のテストループ、テスト用ピア、テストスイートを説明しています。

## ドキュメント

| ドキュメント | 内容 |
|---|---|
| [変更履歴](CHANGELOG.md) | 各バージョンの変更点。Keep a Changelog 形式。英語。 |
| [開発ガイド](docs/desarrollo.md) | ビルド、エミュレーター、テストループ、検証。スペイン語。 |
| [製品資料](specs/ouijazx.md) | 要件、決定事項、測定値、カバレッジ。スペイン語。 |
| [Spectranext バックエンドのメモ](docs/spectranext-backend.md) | カートリッジが何をするか、どの呼び出しがブロックするか。英語。 |
| [サードパーティーのコード](THIRD_PARTY.md) | 再利用したコンポーネントの出所とライセンス。スペイン語。 |

## クレジット

OUIJA! は先行する成果の上に成り立っています。

- **[SpecTalkZX](https://github.com/IgnacioMonge/spectalkzx)**: 画面レンダラー、通知バー、キーボード読み取り。
- **[Shatranj](https://github.com/IgnacioMonge/shatranj)**: 下部メニューのエンジンとロビーの選択画面。
- **Bow Commander** (Shrek / MB Maniax): 64 桁フォント。
- **Ikkle-4** (Jack Oatley): メニューと通知の 4 ピクセルフォント。
- **ZX0** (Einar Saukas): 画面フレームとコードオーバーレイの圧縮。
- **Spectranext**: カートリッジ、そのファームウェアと SDK、公開 MATCH サービス。
- **[FuseX](https://github.com/speccytools/fusex)**: テストに使うエミュレーター。

リビジョン、ライセンス、改変内容は [THIRD_PARTY.md](THIRD_PARTY.md) にあります。

## ライセンス

Copyright © 2026 M. Ignacio Monge García.

OUIJA! は [GNU General Public License バージョン 2](LICENSE) (GPL-2.0-only) のもとで配布されるフリーソフトウェアです。

<div align="center">
<br>
<sub>OUIJA! はバナーに表示される名前です。OuijaZX は開発名で、バイナリーやファイルで使われます。</sub>
</div>
