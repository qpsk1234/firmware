# QZSS みちびき L1S 対応 Fork（l1s-develop）

このブランチ `l1s-develop` は、[meshtastic/firmware](https://github.com/meshtastic/firmware)
の公式 `develop` をベースに、t-miura 氏の `test/jp-tester-261209` と、
QZSS L1S デコーダ（`QzssDcr.cpp`＋コード表）を含む
`test/jp-tester-261202-QZSS-DCR` を merge した Fork です。日本語展開・
重複排除・投稿は QzssDcr 側に寄せています（コード表の MIT ライセンス
表記は `src/gps/QzssDcrCodeTables.LICENSE` を参照）。

SenseCAP T1000-E 向け受信部（AG3335M の PAIR 制御、フレーム2017解析、
間欠受信、`gps_attempt_time` マジック値による設定受け口、L1SSTAT
デバッグログ）は自前実装で、タグ `v2.8.2.d5f1619` ベースの
`l1s-t1000e` ブランチから移植したものです。212ビットの L1S データから
250ビットフレームを復元し、u-blox RXM-SFRBX 形式に合成して QzssDcr へ
渡します。

投稿の有効化は機種で分かれます。画面のある機種では、QzssDcr の元の実装通り
画面UIトグルで有効化し、受信・投稿とも既定はOFFです（画面で受信を有効化するまでは
受信・デコード・ローカル表示も行われません。既に有効化して保存済みの設定は保持されます）。画面のない T1000-E では、
`l1s-t1000e` の元の設計通り、設定アプリ（t1000e-l1s-tool）で L1S を有効化
すると投稿も有効になり、投稿先は設定アプリで指定したセカンダリチャネルです。
指定が無い／無効な場合は LoRa へ投稿せず、ローカル表示のみです。
T1000-E では `QZSS-DCR` チャネルを作成しません（多くのノードが同じ
チャネルへ L1S を投稿する必要はないため）。画面のある機種では元の実装通り、
画面で受信を有効化したときに `QZSS-DCR` チャネルが作成されます。Debug（重複排除の無効化）も設定アプリの指定が QzssDcr 側の
重複排除に効きます。

以下、Meshtastic 公式 README の前に、この Fork の対応内容と設定方法を
記載します。

## 対応内容の概要

- T1000-E 内蔵 GNSS モジュール AG3335M へ PAIR コマンドを送り、QZSS 追尾と
  SLAS を有効化（PAIR066 / PAIR400 / PAIR420、PAIR513 で NVRAM 保存）
- GNSS モジュールが出力するバイナリフレーム 2017 を解析し、L1S データ
  フィールド（212 ビット）を取り出す
- 受信した災危通報（MT43）・DCX（MT44）を日本語に展開し、設定アプリで
  指定したセカンダリチャネルへ投稿（未指定時は投稿せずローカル表示のみ）。
  長文は QzssDcr が分割して送信
- 間欠受信／常時受信のスケジューリング（USB 給電中は常時、など）
- 同一内容の重複排除（QzssDcr の永続キャッシュ）
- Debug フラグ（重複排除の無効化）、能動的受信（1/3/5/10 分から選択）、重複排除キャッシュのリセット（設定アプリから）

診断（config ack と L1SSTAT）はチャネルへ投稿せず、接続中のスマホ宛てのみに送ります。L1SSTAT は能動的受信の 1 分枠では終了時に 1 回、それより長い枠では毎分 1 回で、見えた PRN、MT43/MT44 数、uart=/f17=/bad=、sats=/fix= を含みます。

## L1S の設定方法

設定アプリのリポジトリ：[qpsk1234/t1000e-l1s-tool](https://github.com/qpsk1234/t1000e-l1s-tool)

L1S の設定は**専用の設定アプリ（T1000-E L1S 設定アプリ）**で行う想定ですが、
公式アプリから `l1s-cmd` チャネルへのテキストコマンドでも設定できます（後述）。

- **対応する版の組み合わせ：Firmware l1s-develop（[T1000-E-Mesh-L1S-l1s-develop-20261211.uf2](docs/T1000-E-Mesh-L1S-l1s-develop-20261211.uf2)）＋ 設定アプリ v2.4（[T1000eL1sTool-v2.4.apk](https://github.com/qpsk1234/t1000e-l1s-tool/blob/master/T1000eL1sTool-v2.4.apk)）。**
  能動的受信の時間指定と重複排除リセットはこの組み合わせで使えます（両方一緒に更新してください）
- 設定アプリで、L1S 受信の有効／無効、USB 給電中常時受信、L1S 監視間隔、
  GPS 監視間隔、投稿先チャネル、能動的受信（1/3/5/10 分）、Debug、重複排除リセットを設定・確認できます
- 通常の Meshtastic 利用（メッセージ送受信など）は公式アプリを使ってください。
  BLE 接続は 1 アプリずつなので、設定アプリと公式アプリは同時接続できません

設定値は本体フラッシュの Meshtastic 設定領域に保存されます
（`PositionConfig.gps_attempt_time` のマジック値 `0x4C53xxxx` と
`gps_update_interval`）。アプリ側には保存されません。

### チャネルコマンドによる設定（公式アプリのみ） / Channel commands (official app only)

専用設定アプリの代わりに、公式アプリからテキストコマンドでも設定できます。
公式アプリでセカンダリチャネル **`l1s-cmd`** を作成し（PSK は自分で決めた
ランダムなもの。チャネルは自動作成されません）、そのチャネルへ投稿します。
通常チャネルでの会話には反応しません。

| コマンド | 意味 |
|---|---|
| `!help` / `!l1s help` | 機能説明を表示（既定は日本語） |
| `!l1s ?` | 現在の設定を表示 |
| `!l1s on` / `!l1s off` | L1S 受信の有効／無効 |
| `!l1s min <0-120>` | 受信時間（分。0 で無効） |
| `!l1s per <秒>` | GPS 更新間隔（0 で既定値） |
| `!l1s usb on\|off` | USB 給電中は常時受信 |
| `!l1s ch <0-7>` | 投稿先チャネル番号（0 で投稿なし。手元表示は `l1s-cmd` のみで、チャネル0には出ません） |
| `!l1s dbg on\|off` | Debug（重複排除の無効化） |
| `!l1s act [1\|3\|5\|10]` | 能動的受信（分） |
| `!l1s reset` | 重複排除キャッシュのリセット |
| `!l1s remote on\|off` | LoRa 経由コマンドの許可（既定 OFF） |
| `!l1s lang ja\|en` | 応答言語（既定 `ja`、保存されます） |
| `!l1s @xxxx <コマンド>` | 対象ノード指定（ノード番号の下位4桁） |

- 接続中のスマホからの投稿（ローカル）は常時受け付け、コマンドと応答は
  LoRa へ送信されません（スマホ宛てのみ）。
- LoRa 経由（リモート）のコマンドは、`!l1s remote on` で許可したときだけ
  受け付けます。許可の ON/OFF 自体はローカル投稿でのみ変更でき、
  リモートから許可を有効化することはできません。リモートのブロード
  キャストには対象指定 `@xxxx` が必須です。MQTT 由来のパケットは
  常に拒否します。応答は同じチャネルへ返します。
- 設定値は設定アプリと同じ場所（マジック値）に保存されるので、
  両方式を併用できます。リモート許可フラグと言語設定は本体の
  `/prefs/l1s_cmd.dat` に保存されます。
- **注意**：`l1s-cmd` の PSK が漏れると、リモート許可中は到達範囲内の
  誰でも設定を変更できます（常時受信にしてバッテリーを枯らす等）。
  PSK は推測できないものにし、このチャネルの MQTT uplink/downlink は
  無効にしてください。使わないときは `!l1s remote off` に戻すのが安全です。

Settings can also be changed with text commands from the official app
instead of the dedicated settings app. Create a secondary channel named
**`l1s-cmd`** (with your own random PSK; it is never auto-created) and
post commands there; ordinary channel conversation is ignored.
`!help` / `!l1s help` shows the command list (Japanese by default;
`!l1s lang en` switches replies to English, persisted), `!l1s ?`
shows the current settings, and `on/off`, `min`, `per`, `usb`,
`ch`, `dbg`, `act`, `reset` mirror
the settings-app items above. Local posts (connected phone) are always
accepted and neither the command nor the reply goes out over LoRa.
LoRa (remote) commands are accepted only after a local
`!l1s remote on` (default off); the toggle itself is local-only, remote
broadcasts must name their target with `@xxxx`, and MQTT-origin packets
are always rejected. Values are stored in the same magic word the
settings app writes, so both methods can be mixed. If the `l1s-cmd`
PSK leaks, anyone in range can change settings while remote access is
on: use an unguessable PSK, keep MQTT uplink/downlink off for this
channel, and turn remote access back off when not needed.

災危通報の投稿は、カテゴリ・発表時刻・警報種別・地域を改行して表示します。
地域名がコード表にない場合は `地域名不明(コード1234)` のようにコードも
表示します。長文の分割は従来通り先頭行の `DCR (1/2)` 形式です。

```
DCR 海上警報
12/11 11:35 発表
■海上風警報:
瀬戸内海
■海上濃霧警報:
関東海域北部
関東海域南部
■海上着氷警報:
北海道東方海上
```

DCR posts are line-oriented (category, issued time, then a
`■<warning>:` heading with one region per line); unlisted region codes
are shown as `地域名不明(コード1234)`. Multipart posts keep the
`DCR (1/2)` suffix on the first line.

## T1000-E 向けビルドで対象となる source

L1S 対応の変更は以下のファイルに集約されています（T1000-E 向け部分は
`#ifdef TRACKER_T1000_E` で囲まれ、他機種のビルドには影響しません）。

| パス | 役割 |
|---|---|
| `src/gps/GPS.cpp` | 既存 GPS 処理への差し込み（PAIR 有効化の送信、受信スケジューリング、バイナリフレームの取り込み） |
| `src/gps/L1s.h` | L1S 設定の解釈、受信状態管理、QzssDcr への受け渡し、スマホ宛て診断（L1SSTAT） |
| `src/gps/L1sParser.h` | バイナリフレーム 2017 のパーサ |
| `src/gps/QzssDcr.cpp` / `QzssDcr.h` | t-miura 氏の日本語展開・重複排除・投稿（T1000-E 向け制御は `#ifdef TRACKER_T1000_E`） |
| `src/modules/AdminModule.cpp` | L1S 設定保存の即時反映（再起動なし）と config ack |
| `src/mesh/MeshService.cpp` | メインループからの L1S tick 駆動 |
| `src/modules/L1sCommandModule.cpp` / `.h` | `l1s-cmd` チャネルでのテキストコマンド設定（T1000-E のみ） |
| `src/mesh/Router.cpp` | ローカル投稿のコマンドを LoRa へ漏らさない消費処理（T1000-E のみ） |
| `docs/T1000-E-Mesh-L1S-l1s-develop-20261211.uf2` | ビルド済みファームウェア（tracker-t1000-e） |

## ビルド方法

PlatformIO を使います。

```bash
pio run -e tracker-t1000-e
```

生成物は `.pio/build/tracker-t1000-e/` 配下の
`firmware-tracker-t1000-e-*.uf2` です。

書き込みは、T1000-E を UF2 ブートローダーモードにして PC に接続し、
表示されるドライブへ `.uf2` ファイルをコピーする方法が一般的です
（Meshtastic 公式の書き込み手順も参照してください）。

## M5Stack Unit C6L + U190（AT6668）対応（l1s-c6l ブランチ）

このブランチ `l1s-c6l` では、M5Stack Unit C6L に M5 Unit GPS SMA
（U190、AT6668＋外部アクティブアンテナ）を Grove 直結して、みちびき
L1S 災危通報を受信できます。

- **配線**：Grove ケーブル直結（C6L G5=TX → U190 RX、G4=RX ← U190 TX、
  5V/GND は Grove 経由で供給）。クロス配線は不要です
- **U190 ファーム版数要件**：URANUS6 **V6.3.8.0 以上**が必要です。
  V6.3.2.0 では設定コマンドへ ACK は返りますが L1S 追尾が始まらず、
  `$QZQSM` が出力されません（実機確認済み）。更新は公式手順
  （GnssToolKit3）で行ってください。起動時に版数をログへ出します
  （`AT6668 firmware: SW=URANUS6,...`）
- **受信方式**：Grove UART（115200 8N1）は標準 GPS サブシステムが
  所有し、U190 の NMEA でノード位置・時刻を取得します。同じ UART に
  流れる `$QZQSM` を `GPS::whileActive()` で横取りして
  `src/gps/At6668L1s.cpp` のパーサへ渡し、63桁hex（250ビット
  フレーム＋末尾2bitパディング）を QzssDcr へ渡します。日本語展開・
  重複排除・投稿は T1000-E と共通です。C6L は常時給電前提なので
  間欠受信はなく、位置更新の合間も UART を読み続けて常時受信します
- **標準 GPS との共存**：U190 はプローブで ATGM336H 経路
  （`HW=ATGM336H` / `SW=URANUS6`）になりますが、標準の初期化
  （CAS CFG-NAVX、航法システム7で QZSS を含まない）を送ると
  L1S 追尾が落ち、再捕捉に数分かかります（実機確認済み）。この
  ビルドでは初期化を `$PCAS04,FF`（全衛星系）＋RMC/GGA のみ＋
  CFG-MSG（`$QZQSM` 周期出力）＋`$PCAS06,0` に差し替えており、
  起動時も `$QZQSM` が60秒途絶えたときの再送でも、L1S 追尾を
  落とす設定は送りません。位置情報は U190 から取得できます。
  ただし `gps_mode` が DISABLED / NOT_PRESENT のときは L1S 受信も
  止まります（u-blox M10 の QzssDcr と同じ結合です）
- **投稿ポリシー**：T1000-E に揃えています。`QZSS-DCR` チャネルは
  自動作成せず、指定したチャネルにのみ投稿します。指定なし
  （`ch 0`）の場合は LoRa へ投稿せず、手元表示は `l1s-cmd`
  チャネルのみです（チャネル0には表示されません。`l1s-cmd` が
  ない場合はチャット表示なしで、画面起床・通知のみです）。
  T1000-E と同時受信すると二重投稿になり得るため（重複排除は
  ノード内のみ）、どちらか一方は指定なしにするのが安全です
- **設定**：`l1s-cmd` チャネルへのコマンド投稿で賄います（上記
  チャネルコマンド節と同じ仕組み）。C6L で使えるのは
  `!help`、`!l1s ?`、`!l1s on|off`、`!l1s ch <0-7>`、
  `!l1s dbg on|off`、`!l1s reset`、`!l1s remote on|off`、
  `!l1s lang ja|en`、
  `!l1s @xxxx <コマンド>` です（`min`/`per`/`usb`/`act` は
  常時給電・常時受信のため C6L では使えません）。既定は受信 OFF
  なので、まず `l1s-cmd` チャネルを作成して `!l1s on` してください。
  リモート許可の既定 OFF・ローカル専用トグル・MQTT 拒否は
  T1000-E と同じです

ビルドと書き込み（Windows、設定保持の更新）：

```bash
pio run -e m5stack-unitc6l
```

生成物の更新用 bin（`.pio/build/m5stack-unitc6l/firmware-m5stack-unitc6l-*.bin`、
`.factory.bin` ではない方）と `bin/device-update.bat` を同じフォルダに
置き、`device-update.bat -f <bin> -p COMx` で書き込みます
（要 `py -m pip install esptool`。アンテナを付けてから給電してください）。

**初回書き込み時の注意**：公式ファームウェアやブリッジファームウェアから
移行する場合は、更新用 bin だけでは起動直後に
`assert failed: block_locate_free heap_tlsf.c` で再起動ループになることが
あります（実機確認済み。アプリ本体ではなく、グローバルコンストラクタ実行時の
ヒープ破壊として現れます）。このビルドと対になるブートローダーと
パーティションテーブルも一緒に書き込んでください。設定領域（spiffs）は
消えないので、チャネルや設定は保持されます。

```bat
py -m esptool --chip esp32c6 --port COMx --baud 115200 write-flash 0x0 bootloader.bin 0x8000 partitions.bin 0x10000 firmware-m5stack-unitc6l-*.bin
```

`bootloader.bin` と `partitions.bin` はビルド生成物
（`.pio/build/m5stack-unitc6l/`）にあります。一度この組み合わせで起動すれば、
以降の更新は `device-update.bat` だけで構いません。

> 訂正（2026-12-12）：実機ではブートローダー＋パーティションテーブルを
> 一緒に書いても同じヒープassertで再起動ループが続いたため、
> ブートローダー不一致が原因という見立ては外れました。現在、
> L1S無効版／QzssDcrのみ版との切り分け中です。

### M5Stack Unit C6L + U190 (AT6668) support (l1s-c6l branch)

On this `l1s-c6l` branch, an M5Stack Unit C6L with an M5 Unit GPS SMA
(U190, AT6668 + external active antenna) on the Grove port can receive
Michibiki L1S disaster reports. Wiring is a straight Grove cable
(C6L G5=TX -> U190 RX, G4=RX <- U190 TX, 5V/GND via Grove).
The U190 needs URANUS6 **V6.3.8.0 or later**: V6.3.2.0 ACKs the setup
commands but never tracks L1S and emits no `$QZQSM` (verified on
hardware); the version is logged at boot. The standard GPS subsystem
owns the Grove UART (115200 8N1) and takes node position/time from
the U190's NMEA, while `$QZQSM` lines on the same UART are hooked in
`GPS::whileActive()` and parsed by `src/gps/At6668L1s.cpp` into
250-bit frames for QzssDcr; reception is continuous (USB powered,
the UART keeps being read between position updates). The U190
probes as ATGM336H (`HW=ATGM336H` / `SW=URANUS6`), but the stock
init (CAS CFG-NAVX, navigation system 7 without QZSS) drops L1S
tracking and re-acquisition takes minutes (verified on hardware),
so this build replaces it with `$PCAS04,FF` (all constellations) +
RMC/GGA only + CFG-MSG (periodic `$QZQSM`) + `$PCAS06,0`, and never
sends anything that drops L1S tracking, at boot or when re-sending
init after 60 s without `$QZQSM`. Position comes from the U190;
note L1S reception also stops when `gps_mode` is DISABLED or
NOT_PRESENT (same coupling as the u-blox M10 QzssDcr path).
Posting follows the T1000-E policy: no auto-created `QZSS-DCR`
channel, post only to the selected channel, none selected (`ch 0`)
= no LoRa post and local display on the `l1s-cmd` channel only
(never channel 0; no chat display if `l1s-cmd` does not exist).
This also avoids double-posting when a T1000-E receives the
same report; dedup is per-node). Settings use the `l1s-cmd` channel
commands above, limited on C6L to `!help`, `?`, `on|off`, `ch`,
`dbg`, `reset`, `remote`, `lang`, `@xxxx` (reception defaults to off: create
the channel and post `!l1s on` first). Build with
`pio run -e m5stack-unitc6l` and flash the update `.bin` (not
`.factory.bin`) with `bin/device-update.bat -f <bin> -p COMx` on
Windows to keep settings.

**First-flash note**: coming from the stock firmware or a bridge
firmware, flashing only the update `.bin` can boot-loop with
`assert failed: block_locate_free heap_tlsf.c` right after reset
(verified on hardware; it surfaces as heap corruption during global
constructors, before the app itself runs). Write the matching
bootloader and partition table from the same build as well; the
settings area (spiffs) is untouched, so channels and settings are
kept:

```bat
py -m esptool --chip esp32c6 --port COMx --baud 115200 write-flash 0x0 bootloader.bin 0x8000 partitions.bin 0x10000 firmware-m5stack-unitc6l-*.bin
```

`bootloader.bin` and `partitions.bin` are in the build output
(`.pio/build/m5stack-unitc6l/`). Once it boots with this combination,
later updates only need `device-update.bat`.

> Correction (2026-12-12): on hardware the same heap assert and
> reboot loop continued even with the matching bootloader and
> partition table, so the bootloader-mismatch theory was wrong.
> Bisection against plain / QzssDcr-only builds is in progress.

## 注意

- 対象機種は SenseCAP T1000-E（Meshtastic 版）と、l1s-c6l ブランチでは M5Stack Unit C6L＋U190 です
- 技適の証明範囲と JP リージョン運用の関係は、各自で確認してください

---

<div align="center" markdown="1">

<img src=".github/meshtastic_logo.png" alt="Meshtastic Logo" width="80"/>
<h1>Meshtastic Firmware</h1>

![GitHub release downloads](https://img.shields.io/github/downloads/meshtastic/firmware/total)
[![CI](https://img.shields.io/github/actions/workflow/status/meshtastic/firmware/main_matrix.yml?branch=master&label=actions&logo=github&color=yellow)](https://github.com/meshtastic/firmware/actions/workflows/ci.yml)
[![CLA assistant](https://cla-assistant.io/readme/badge/meshtastic/firmware)](https://cla-assistant.io/meshtastic/firmware)
[![Fiscal Contributors](https://opencollective.com/meshtastic/tiers/badge.svg?label=Fiscal%20Contributors&color=deeppink)](https://opencollective.com/meshtastic/)
[![Vercel](https://img.shields.io/static/v1?label=Powered%20by&message=Vercel&style=flat&logo=vercel&color=000000)](https://vercel.com?utm_source=meshtastic&utm_campaign=oss)
[![MemBrowse](https://membrowse.com/badge.svg)](https://membrowse.com/public/meshtastic/firmware)

<a href="https://trendshift.io/repositories/5524" target="_blank"><img src="https://trendshift.io/api/badge/repositories/5524" alt="meshtastic%2Ffirmware | Trendshift" style="width: 250px; height: 55px;" width="250" height="55"/></a>

</div>

</div>

<div align="center">
	<a href="https://meshtastic.org">Website</a>
	-
	<a href="https://meshtastic.org/docs/">Documentation</a>
</div>

## Overview

This repository contains the official device firmware for Meshtastic, an open-source LoRa mesh networking project designed for long-range, low-power communication without relying on internet or cellular infrastructure. The firmware supports various hardware platforms, including ESP32, nRF52, RP2040/RP2350, and Linux-based devices.

Meshtastic enables text messaging, location sharing, and telemetry over a decentralized mesh network, making it ideal for outdoor adventures, emergency preparedness, and remote operations.

### Get Started

- 🔧 **[Building Instructions](https://meshtastic.org/docs/development/firmware/build)** - Learn how to compile the firmware from source.
- ⚡ **[Flashing Instructions](https://meshtastic.org/docs/getting-started/flashing-firmware/)** - Install or update the firmware on your device.

Join our community and help improve Meshtastic! 🚀

## Stats

![Alt](https://repobeats.axiom.co/api/embed/8025e56c482ec63541593cc5bd322c19d5c0bdcf.svg "Repobeats analytics image")
