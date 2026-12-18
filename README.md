# QZSS みちびき L1S 対応 Fork（l1s-develop）

みちびき L1S の災危通報を受信し、日本語に展開して指定チャネルへ投稿する [Meshtastic](https://meshtastic.org) Firmware の Fork です。仕様の詳細は [docs/L1S-SPEC.md](docs/L1S-SPEC.md) を参照してください。

## 対応機種

| 機種 | GNSS | 受信 | 状態 |
|---|---|---|---|
| SenseCAP T1000-E | AG3335M | MT43 / MT44（DCX） | 実機確認済み |
| M5Stack Unit C6L + U190 | AT6668 | 現状 MT43 のみ（MT44 は受信できていません） | 実機確認済み |
| M5Stack Cardputer Adv | AT6668（Cap） | 現状 MT43 のみ | ビルド対応・実機確認中 |
| Seeed XIAO S3 | AT6668 | 現状 MT43 のみ | ビルド対応・未検証 |
| T-Deck 系 / T-LoRa Pager 系 | u-blox M10 等 | MT43 / MT44 | ビルド対応・未検証 |

U190 は URANUS6 V6.3.8.0 以上が必要です。

## 動作の要点

- L1S 受信は全機種とも既定 OFF。有効化は画面機種では画面トグル、T1000-E / C6L では後述のコマンドです。
- 投稿先は指定したセカンダリチャネルのみ。未指定（`ch 0`）では LoRa へ投稿しません。`QZSS-DCR` チャネルは自動作成しません。
- 画面機種で投稿先が無い場合はチャネル0へ手元表示のみ。T1000-E / C6L で `ch 0` の場合、手元表示は `l1s-cmd` チャネルのみです。
- 同じ内容の重複投稿は永続キャッシュで抑止します。

表示形式（地域警報系）:

```
DCR 海上警報
12/18 23:35 発表

**海上風警報**
瀬戸内海
```

警報名は太字、地域名は1件1行、複数警報ではグループ間に空行が入ります。分割送信時の番号は見出し直後です（例: `DCR (1/2) 海上警報`）。

## 設定（設定アプリ不要）

公式アプリでセカンダリチャネル `l1s-cmd` を作成し（自動作成されません。PSK は推測できないランダムなものにし、このチャネルの MQTT uplink/downlink は無効にしてください）、そのチャネルへコマンドを投稿します。通常チャネルには反応しません。

| コマンド | 意味 |
|---|---|
| `!help` / `!l1s help` | 機能説明（既定は日本語） |
| `!l1s ?` | 現在の設定 |
| `!l1s on` / `!l1s off` | L1S 受信の有効／無効 |
| `!l1s ch <0-7>` | 投稿先チャネル（0 で投稿なし） |
| `!l1s min <0-120>` / `per <秒>` / `usb on\|off` / `act [1\|3\|5\|10]` | T1000-E の受信時間・GPS 更新間隔・USB 給電中常時受信・能動的受信 |
| `!l1s dbg on\|off` / `!l1s reset` | Debug（重複排除の無効化）／重複排除キャッシュのリセット |
| `!l1s remote on\|off` | LoRa 経由コマンドの許可（既定 OFF、変更はローカル投稿のみ） |
| `!l1s lang ja\|en` | 応答言語（既定 `ja`） |
| `!l1s @xxxx <コマンド>` | 対象ノード指定（ノード番号の下位4桁） |

C6L + U190 は常時受信のため `min` / `per` / `usb` / `act` は使えません。リモート許可中もブロードキャストには `@xxxx` が必須で、MQTT 由来のコマンドは拒否します。

## 日本のプリセット方針

公式プリセット化はまだ追いついていませんが、日本のユーザー間で下記設定に統一しようという動きがあります。この Fork では「新プリセット設定（261217版）」を推奨します（公式の推奨設定ではありません）。順番に上書きし、画面ごとに保存／適用してください。

1. Channels（Ch.0）: Name -> **LiteFast**
2. LoRa: Use Preset -> **Off**
3. LoRa: Bandwidth -> **125**
4. LoRa: Spreading Factor -> **9**
5. LoRa: Coding Rate -> **5**
6. LoRa: Frequency Slot -> **13**
7. LoRa: Override Frequency -> **923.0**
8. ノード・アプリ双方を再起動（スマホアプリはタスクキル推奨）

技適の証明範囲と JP リージョン運用の関係は各自で確認してください。

## ビルド方法（各自でビルドしてください）

ビルド済み Firmware は配布していません。[PlatformIO](https://platformio.org) を用意し、このブランチを clone して機種ごとの env でビルドしてください。

```sh
git clone -b l1s-develop https://github.com/qpsk1234/firmware.git
cd firmware
pio run -e tracker-t1000-e        # SenseCAP T1000-E
pio run -e m5stack-unitc6l        # M5Stack Unit C6L
pio run -e m5stack-cardputer-adv  # M5Stack Cardputer Adv
pio run -e seeed-xiao-s3          # Seeed XIAO S3
pio run -e t-deck-tft             # T-Deck 系
pio run -e tlora-pager-tft        # T-LoRa Pager 系
```

書き込みの要点:

- T1000-E: ビルド生成物の uf2 を、ブートローダーモードでマウントされるドライブへコピーします。
- C6L: アンテナを付けてから USB 接続し、ダウンロードモードで設定保持の更新用 bin を書きます（例: `device-update.bat -f <bin> -p COMx`）。factory 版と更新用 bin を取り違えないでください。
- その他: Meshtastic 公式の書き込み手順に従ってください。カスタム Firmware のため、起動しなくなる場合も含め自力で復帰できる人向けです。

Cardputer Adv は PSRAM が無く Heap が厳しいため、variant 限定でノード上限120やキャッシュ削減などの暫定メモリ削減を入れています（上流や他機種の既定とは異なります）。

## ベース・差分・クレジット

ベースは t-miura 氏の [test/jp-tester-261212-QZSS-DCR-EBTKS](https://github.com/t-miura/firmware/tree/test/jp-tester-261212-QZSS-DCR-EBTKS) で、その後の更新（router/UDP 修正、QZSS 転送の堅牢化、JP プリセット更新、AT6668 probe の自己修復、日本語表示形式）も取り込み済みです。ベースとの差分は、受信既定 OFF、リモート許可既定 OFF、投稿先指定チャネルのみ（`QZSS-DCR` 自動作成なし）、画面機種の手元表示、この README と L1S-SPEC、OFUSE リンクです。

QzssDcr の核は sake846 san が first author、t-miura 氏は assistance です。huge tnx sake846 san! コード表は azarashi 由来で、MIT ライセンス表記は `src/gps/QzssDcrCodeTables.LICENSE` を参照してください。

## 支援

気に入ったら、開発費用の足しにお布施いただけるとうれしいです：[OFUSEで応援する](https://ofuse.me/91cfb3e9)

---

English summary: This fork receives QZSS Michibiki L1S disaster reports and posts them in Japanese to a designated Meshtastic channel. T1000-E (AG3335M) supports MT43/MT44; AT6668 devices currently receive MT43 only. Reception and remote commands are off by default, posting goes only to the channel you specify, and no QZSS-DCR channel is auto-created. No prebuilt firmware is distributed; build it yourself with PlatformIO as shown above. See [docs/L1S-SPEC.md](docs/L1S-SPEC.md) for details.
