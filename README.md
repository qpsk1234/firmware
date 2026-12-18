# QZSS みちびき L1S 対応 Fork（feat/c6l-max-m10s-l1s）

SenseCAP T1000-E（AG3335M）ではみちびき L1S の災危通報（MT43）・DCX（MT44）を、M5Stack Unit C6L + U190（AT6668）では現状 MT43 のみ（MT44 は受信できていません）を、C6L + MAX-M10S では MT43・DCX（MT44）を受信し、日本語に展開して指定チャネルへ投稿する Fork です。解析結果と仕様は [docs/L1S-SPEC.md](docs/L1S-SPEC.md) を参照してください。

## ベースとクレジット / Base and credits

このブランチは `l1s-develop` から派生したカスタムブランチで、C6L + MAX-M10S 対応を追加したものです。t-miura 氏の更新（router/UDP 修正、QZSS 転送の堅牢化、JP プリセットのテスト更新、AT6668 probe の自己修復）と日本語表示形式の更新も取り込み済みです。

QzssDcr の核は sake846 san のコードがベースで、sake846 san が first author、t-miura 氏は assistance として微修正を加えた形です。huge tnx sake846 san! コード表は azarashi 由来で、MIT ライセンス表記は `src/gps/QzssDcrCodeTables.LICENSE` を参照してください。

## リモート側との差分 / Differences from the remote base

- L1S 受信の既定は全機種 OFF です。画面機種は画面トグル、T1000-E / C6L は `l1s-cmd` コマンドで有効化します（保存済み設定は保持されます）。
- リモートコマンド許可（`!l1s remote on|off`）は既定 OFF で、ON/OFF の変更はローカル投稿のみです。リモートのブロードキャストには `@xxxx` 対象指定が必須で、MQTT 由来は拒否します。
- 画面機種で投稿先チャネルが無い場合は、チャネル0へ手元表示のみ行います（LoRa へは投稿しません）。T1000-E / C6L で `ch 0` の場合は LoRa 投稿なし、手元表示は `l1s-cmd` チャネルのみです。
- この README と [docs/L1S-SPEC.md](docs/L1S-SPEC.md)、ビルド済み uf2、OFUSE リンクはこの Fork 側の追加です。

## 設定（設定アプリ不要）

専用の設定アプリは不要です。公式アプリでセカンダリチャネル `l1s-cmd` を作成し（PSK は自分で決めたランダムなもの。自動作成されません）、そのチャネルへテキストコマンドを投稿して設定します。通常チャネルでの会話には反応しません。

| コマンド | 意味 |
|---|---|
| `!help` / `!l1s help` | 機能説明（既定は日本語） |
| `!l1s ?` | 現在の設定 |
| `!l1s on` / `!l1s off` | L1S 受信の有効／無効 |
| `!l1s min <0-120>` / `!l1s per <秒>` / `!l1s usb on\|off` | T1000-E の受信時間・GPS 更新間隔・USB 給電中常時受信 |
| `!l1s ch <0-7>` | 投稿先チャネル（0 で投稿なし） |
| `!l1s dbg on\|off` / `!l1s reset` | Debug（重複排除の無効化）／重複排除キャッシュのリセット |
| `!l1s act [1\|3\|5\|10]` | T1000-E の能動的受信（分） |
| `!l1s remote on\|off` | LoRa 経由コマンドの許可（既定 OFF、変更はローカルのみ） |
| `!l1s lang ja\|en` | 応答言語（既定 `ja`、保存されます） |
| `!l1s @xxxx <コマンド>` | 対象ノード指定（ノード番号の下位4桁） |

C6L + U190 は常時給電・常時受信のため `min` / `per` / `usb` / `act` は使えません。U190 は URANUS6 V6.3.8.0 以上が必要です。AT6668 では現状 MT43 のみで、MT44（DCX）は受信できていません。投稿先を指定しない場合、多くのノードが同じ共有チャネルへ投稿しないよう、LoRa へは投稿しません。`l1s-cmd` の PSK が漏れるとリモート許可中に設定を変更されるため、推測できない PSK にし、このチャネルの MQTT uplink/downlink は無効にしてください。

ビルド済み T1000-E uf2: [docs/T1000-E-Mesh-L1S-l1s-develop-20261214.uf2](docs/T1000-E-Mesh-L1S-l1s-develop-20261214.uf2)。自前ビルドは `pio run -e tracker-t1000-e`（T1000-E）/ `pio run -e m5stack-unitc6l`（C6L）です。技適の証明範囲と JP リージョン運用の関係は各自で確認してください。

## C6L + MAX-M10S（feat/c6l-max-m10s-l1s ブランチ）

AT6668（U190）は現状 MT43 のみで MT44（DCX）は受信できていないため、C6L の Grove UART に u-blox MAX-M10S を繋ぎ、UBX-RXM-SFRBX で MT43 / MT44 とも受信する代替構成です。モジュールは自動判別するので、U190（AT6668）と MAX-M10S のどちらを繋いでも同じファームウェアで動作します（同時接続は不可）。

配線（C6L Grove）: C6L G4（RX）← MAX-M10S TX、C6L G5（TX）→ MAX-M10S RX、GND 共通。電源は要注意で、MAX-M10S モジュール自体の上限は 3.6V です。ブレイクアウト基板にレギュレータが載っていることを確認できるまでは、Grove の 5V を直結しないでください（基板のピンシルクとレギュレータ有無を先に確認）。アンテナは U.FL に GNSS アンテナを接続してください。

設定は U190 と同じです。GPS モードを有効にし、`l1s-cmd` チャネルで `!l1s on` と `!l1s ch <投稿先番号>` を投稿します（受信既定 OFF、投稿先未指定では LoRa 投稿なし）。本体メニューの QZSS トグルでも同じ設定を変更できます。MAX-M10S の既定ボーレート 9600 / 38400 は自動検出し、検出後に UART を 115200 へ引き上げます（RAM のみ、再起動時は再検出）。位置情報は NMEA（GGA/RMC）で従来どおり取得します。

実機確認済み（2026-12-18）: C6L + MAX-M10S ブレイクアウト基板で自動判別とボーレート引き上げ、MT43 / MT44 受信（30秒で MT43=18、MT44=20、CRC 全一致）。未検証項目: 投稿の長時間稼働、位置情報との共存の長時間確認、U190 へ戻したときの自動判別。

## 災危通報の表示形式

地域警報系（気象・洪水・海上）は、見出し・発表時刻・空行・太字の警報名・地域名（1件1行）の形式で、複数警報がある場合は警報グループ間に空行が入ります。分割送信時の番号は見出し直後に入ります（例: `DCR (1/2) 海上警報`）。

```
DCR 海上警報
12/18 23:35 発表

**海上風警報**
瀬戸内海
```

## 日本のプリセット方針 / Japan preset

公式プリセット化はまだ追いついていませんが、日本のユーザー間で下記設定に統一しようという動きがあります。状況を見つつではありますが、この Fork では下記「新プリセット設定（261217版）」を推奨します（公式の推奨設定ではありません）。

※順番に既存の値を上書きする形で設定し、それぞれの画面の設定が終わったら保存／適用してください

1. Channels／チャンネル（Ch.0／0番チャンネル）: Name／名前 -> **LiteFast**
2. LoRa: Use Preset／プリセットを使用 -> **Off／オフ**
3. LoRa: Bandwidth／帯域 -> **125**
4. LoRa: Spreading Factor／拡散率 -> **9**
5. LoRa: Coding Rate／符号化レート -> **5**
6. LoRa: Frequency Slot／周波数スロット -> **13**
7. LoRa: Override Frequency／周波数の上書 -> **923.0**
8. ノード・アプリ双方を再起動（スマホアプリはタスクキル推奨）

An official preset has not caught up yet, but Japanese users are moving to standardize on the settings above. This fork recommends them for now, while watching how the situation develops; they are not an official recommendation.

## Cardputer Adv の暫定メモリ削減設定 / Temporary memory settings for Cardputer Adv

2026-12-14、Cardputer Adv（PSRAM なし）で Heap 空き約3.5KBとなり、BLE の設定取得が `BLE_INIT: Malloc failed` で止まる問題を確認しました。対策として暫定的に、Cardputer Adv variant 限定でノード上限120、`MAX_RX_TOPHONE` 8、各種キャッシュ削減、Paxcounter / WebServer / Audio 除外を入れています。上流や他機種の既定とは異なる暫定対応で、実機確認中です。

On 2026-12-14 the Cardputer Adv (no PSRAM) was down to about 3.5 KB of free heap and BLE config download failed with `BLE_INIT: Malloc failed`. As a temporary measure, the Cardputer Adv variant only now uses a 120-node cap, `MAX_RX_TOPHONE` 8, smaller caches, and excludes Paxcounter / WebServer / Audio. This differs from upstream and other devices and is still being verified on hardware.

## 支援 / Support

気に入ったら、開発費用の足しにお布施いただけるとうれしいです：[OFUSEで応援する](https://ofuse.me/91cfb3e9)

If you find this useful, a small donation toward development costs via [OFUSE](https://ofuse.me/91cfb3e9) would be appreciated.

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
