# SenseCAP T1000-E 向け QZSS みちびき L1S 対応 Fork

このリポジトリは、[meshtastic/firmware](https://github.com/meshtastic/firmware)
（タグ `v2.8.2.d5f1619`）をベースに、**SenseCAP T1000-E 用の QZSS みちびき
L1S（災危通報）対応**を反映した Fork です。ブランチ `l1s-t1000e` がその変更です。
以下は Meshtastic 公式 README です。

## 対応内容の概要

- T1000-E 内蔵 GNSS モジュール AG3335M へ PAIR コマンドを送り、QZSS 追尾と
  SLAS を有効化（PAIR066 / PAIR400 / PAIR420、PAIR513 で NVRAM 保存）
- GNSS モジュールが出力するバイナリフレーム 2017 を解析し、L1S データ
  フィールド（212 ビット）を取り出す
- 受信した災危通報（MT43）・DCX（MT44）を日本語に展開し、指定した
  セカンダリチャネルへ投稿。長文は 160 バイトごとに分割して 5 秒間隔で送信
- 間欠受信／常時受信のスケジューリング（USB 給電中は常時、など）
- 同一内容の重複排除（24 時間）
- Debug フラグ（重複排除の無効化）と能動的受信（60 秒枠の即時受信）

受信状態（L1SSTAT）はチャネルへ投稿せず、デバッグログ（LogRadio）へ出力します。出力はGPSスレッドが動いている間（受信枠の中や常時受信時）に約1分ごとで、GPS更新間隔を長くして間欠受信にしている間は、受信枠の外では出力されません。

## L1S の設定方法

設定アプリのリポジトリ：[qpsk1234/t1000e-l1s-tool](https://github.com/qpsk1234/t1000e-l1s-tool)

L1S の設定は、通常の Meshtastic 公式アプリではなく、**専用の設定アプリ
（T1000-E L1S 設定アプリ）で行う想定**です。

- 設定アプリ APK: [docs/T1000eL1sTool-v2.0.apk](docs/T1000eL1sTool-v2.0.apk)
- 設定アプリで、L1S 受信の有効／無効、USB 給電中常時受信、L1S 監視間隔、
  GPS 監視間隔、投稿先チャネル、能動的受信、Debug を設定・確認できます
- 通常の Meshtastic 利用（メッセージ送受信など）は公式アプリを使ってください。
  BLE 接続は 1 アプリずつなので、設定アプリと公式アプリは同時接続できません

設定値は本体フラッシュの Meshtastic 設定領域に保存されます
（`PositionConfig.gps_attempt_time` のマジック値 `0x4C53xxxx` と
`gps_update_interval`）。アプリ側には保存されません。

## T1000-E 向けビルドで対象となる source

L1S 対応の変更は以下のファイルに集約されています（すべて
`#ifdef TRACKER_T1000_E` で囲まれ、他機種のビルドには影響しません）。

| パス | 役割 |
|---|---|
| `src/gps/GPS.cpp` | 既存 GPS 処理への差し込み（PAIR 有効化の送信、受信スケジューリング、バイナリフレームの取り込み） |
| `src/gps/L1s.h` | L1S 設定の解釈、受信状態管理、チャネル投稿、分割送信キュー、重複排除、L1SSTAT 出力 |
| `src/gps/L1sParser.h` | バイナリフレーム 2017 のパーサ |
| `src/gps/L1sText.h` | 災危通報の日本語展開（コード表と文生成、UTC→JST 変換） |
| `L1S-CHANGES.md` | 変更内容の詳細まとめ |
| `android-l1s-full.patch` | Meshtastic-Android へ L1S 表示機能を足す場合のパッチ（参考） |

詳細は [L1S-CHANGES.md](L1S-CHANGES.md) を参照してください。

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

## 注意

- 対象機種は SenseCAP T1000-E（Meshtastic 版）のみです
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
