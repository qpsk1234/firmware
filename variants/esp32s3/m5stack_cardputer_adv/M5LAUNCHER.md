# Cardputer Adv を M5Launcher からインストールする

対象: M5Stack Cardputer Adv + Cap LoRa-1262（Meshtasticキット）、
variant `m5stack-cardputer-adv`、ブランチ `l1s-cardputer-m5launcher`（ローカルのみ）。

## 仕組みと、このブランチで変えたこと

M5Launcher は merged イメージ（0x8000 にパーティションテーブルを持つ
フルイメージ）を受け取ると、テーブルを読んで最初のアプリ領域
（factory / ota_0 / test）を実測サイズでスロット化し、SPIFFS/LittleFS
データパーティションをラベル付きで再作成する。

ただしラベルが `spiffs` のデータパーティションは特別扱いされる
（Launcher 3.1.0 のソースで確認）。

- ペイロードのコピーが任意になる。Ask/Avoid SPIFFS 設定が無効
  （既定）だとコピー自体が省略される
- サイズが宣言値ではなく「残りのフラッシュ全部」になる。
  他のアプリを入れる余地が消える

Meshtastic の既定レイアウト（default_8MB.csv）はまさに `spiffs`
ラベルで、しかも factory イメージに LittleFS の実体が含まれない。
そのままでは設定・ノード情報の保存領域が予測できない形になる。

このブランチの対策は3点。

1. `partitions_m5launcher.csv`: LittleFS パーティションのラベルを
   `meshdata` にし、app0 の直後（0x340000、1.5MiB）に置く。
   ラベルが `spiffs` でなければ Launcher は宣言サイズちょうどで
   再作成し、ペイロードをそのままコピーする。app1（Meshtastic OTA
   ローダー用スロット）は meshdata の後ろに残すので、merged
   イメージを単体で 0x0 に焼く従来の使い方も壊れない。
2. `src/FSCommon.cpp`: ESP32 の FS マウントは、実行中の
   パーティションテーブルに `meshdata` があればそれを、なければ
   従来の `spiffs` をマウントする。既存の default_8MB 構成に
   アプリだけ更新してもファイルシステムは引き継がれる。
3. `bin/make_m5launcher_merged.py`: factory イメージに littlefs
   イメージを宣言オフセットへ配置した merged イメージを作る。
   パーティションテーブル読み戻し、アプリ実測サイズ、LittleFS
   マジック、合計サイズを検証してから書き出す。ラベルが `spiffs`
   の場合は警告する。

本体コードのその他の確認結果。

- OTA: Meshtastic の自己OTAは ota_1 パーティションに専用ローダー
  （project_name が MeshtasticOTA 系）がある場合のみ開始する。
  Launcher 配下では ota_1 が存在しないか別アプリなので、開始前に
  エラーで止まる。他アプリのスロットを上書きすることはない。
  更新は Launcher から再インストールする。
- deep sleep: Launcher のブートローダーは電源ONと deep sleep
  復帰で Launcher を起動し、esp_restart 等の再起動では選択中
  アプリを起動する。Meshtastic のシャットダウン／deep sleep
  からの復帰では一度 Launcher のスプラッシュを経由する
  （タイムアウトでアプリに戻る。ENTER でメニュー）。
  Launcher 側設定で deep sleep 復帰時の Launcher 起動を
  無効化もできるが、その場合の戻り方は要確認。
- nvs: Launcher と共有される。Meshtastic 側の利用は
  MeshtasticOTA 名前空間の Preferences と NimBLE のボンド情報で、
  Launcher の名前空間とは衝突しない見込み（実機未確認）。

## ビルドと merged イメージ生成

```
pio run -e m5stack-cardputer-adv
python3 bin/make_m5launcher_merged.py \
  --factory .pio/build/m5stack-cardputer-adv/firmware.factory.bin \
  --littlefs .pio/build/m5stack-cardputer-adv/littlefs.bin \
  -o firmware-m5stack-cardputer-adv.m5launcher.bin
```

生成した merged イメージを SD カードに入れ、Launcher の
SD インストールから選ぶ。WebUI 経由のインストールでも同じ
レイアウト判定になる。

容量の目安（8MB機）: Launcher 本体（test スロット約1.375MiB）+
Meshtastic アプリ実測約2.64MiB + meshdata 1.5MiB で、残りは
他のアプリ用に空く。

## 実機確認項目（未検証）

- Launcher から merged イメージをインストールできるか
  （SPIFFS Yes/No の質問が出ないこと）
- 起動し、Region・チャンネル等の設定が保存・再起動後も保持
  されるか（meshdata が 1.5MiB で作られているか。Launcher の
  PMan でパーティション一覧を確認）
- 電源入れ直し: Launcher スプラッシュ → タイムアウトで
  Meshtastic 起動。ENTER で Launcher メニューに戻れるか
- Meshtastic 内の再起動（設定変更時など）で Launcher を
  経由せず Meshtastic に戻るか
- シャットダウン／deep sleep 復帰時の挙動
- BLE ペアリングと再接続（共有 nvs の影響）
- 本体画面での日本語表示、`!l1s ?` 応答、AT6668 での L1S 受信
- Meshtastic アプリからの OTA がエラーで止まること
  （実行はしない方がよい。止まることの確認のみ）

## 注意

- このブランチはローカル実験用。GitHub へは push していない。
- merged イメージを esptool で 0x0 に直接焼くこともできる
  （単体構成になる。Launcher は消える）。焼く前に 8MB 全体の
  バックアップ推奨。
- Cap LoRa-1262 の技適証明範囲と JP LongFast 既定のずれは
  既知の注意点のまま。
