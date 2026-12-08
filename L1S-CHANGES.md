# T1000-E L1Sカスタムファームウェア 機能別変更箇所まとめ

ベース：meshtastic/firmware v2.8.2（タグ `v2.8.2.d5f1619`）、対象 `tracker-t1000-e`（nRF52840 / AG3335M GNSS）。
変更ファイルは実質2つだけ：既存 `src/gps/GPS.cpp` への差し込みと、新規 `src/gps/L1s.h`＋`src/gps/L1sParser.h`。
すべて `#ifdef TRACKER_T1000_E` で囲ってあり、他機種には影響しない。

PRとして切り分けるなら、下の機能単位（1〜8）がそのまま分割単位になる。依存関係は 1→2→3→4 が本線で、5・6・7・8 は 4 の上に乗る独立追加。
（v6 時点で更新：訓練情報 RC=7 の通過、L1SSTAT への切り分け項目追加、GPS 更新間隔 10 秒以上での `down()` 無効化、デバッグログ追加を反映）

---

## 1. 設定の受け口（マジック値方式）

新しい設定項目（protobuf）を増やさず、既存の `config.position.gps_attempt_time` にマジック値 `0x4C53xxxx`（"LS"）で設定を埋め込む。

- `src/gps/L1s.h`：`settings()` / `enabled()` / `channel()` / `continuous()` / `due()` / `done()`
  - 上位16ビット `0x4C53` が有効フラグ、下位8ビット＝毎回の受信分数（1〜120）、ビット8＝USB給電中は常時受信、ビット9〜12＝投稿先チャネル番号
  - `fixed_position` のときは無効（固定位置運用と競合させない）
  - 受信分数×60秒 ≧ GPS更新間隔なら連続受信とみなす
- アプリ側はPosition設定画面の専用UIからこの値を読み書きする（Androidパッチ側）。

PR化の注意：上流に投げるなら本来はprotobufへの正式な設定追加が筋。マジック値方式は「設定項目を増やさずに試せる」ための実験用ショートカットとして説明するのがよい。

## 2. L1S/SLASを有効化するGNSS設定（PAIRコマンド）

AG3335M（Quectel系）へPAIRコマンドを送り、QZSS追尾とSLASを有効化する。PAIR513でNVRAMへ保存する（v8で復帰）。

- `src/gps/GPS.cpp` `GPS::setup()`（1058行付近）：L1S有効時は起動時に `PAIR066,1,1,1,1,1,0`（GPS/GLONASS/Galileo/BeiDou/QZSS有効化）を送り、1.8秒待つ。
- `src/gps/GPS.cpp` `GPS::setup()`（1084行付近）：`PAIR513`（NVRAM保存）を送る。v6まではL1S有効時に送らない（揮発性）形にしていたが、モジュール再起動でQZSS有効化が消える疑いがあり、v8で元のファームと同じ常時保存に戻した。
- `src/gps/GPS.cpp` `GPS::runOnce()`（1694行付近）：GNSS起動のたびに、UARTを詰まらせないよう時間差でコマンドを送る。
  - +150ms `PAIR382,1`（スリープロック）
  - +500ms `PAIR066,1,1,1,1,1,0`（QZSS有効化）
  - +2500ms `PAIR410,0`（SBAS探索オフ）
  - +3200ms `PAIR420,1`（SLAS探索オン）
  - +4000ms `PAIR400,3`（DGPSモード＝SLAS）

## 3. 間欠受信の電源制御

GPSの電源制御に割り込み、起動周期（GPS更新間隔）ごとに指定分数だけGNSSを起こす。

- `src/gps/GPS.cpp` `GPS::runOnce()`（1694行付近）：L1S有効時、`due()` ならGNSSを起こし、起動時刻を記録。RTC/SLEEP割り込みピンを叩いてモジュールを起こす。
- 同（1797行付近）：L1S有効時は通常の「測位できたら寝る」判定を無効化し、受信時間いっぱい起こし続ける。
- 同（1810行付近）：`done()`（受信時間経過）で `PAIR382,0`（スリープロック解除）→ SLEEP_INT → GNSS停止 → ハードスリープへ。
- `src/gps/GPS.cpp` `GPS::setPowerState()`（1321行付近）：電源状態遷移で `L1s::running` を落とす。
- USB給電中は常時受信（`NRF_POWER->USBREGSTATUS` のVBUS検出）。バッテリー時は間欠が既定で、受信分数を起動周期以上にすれば常時監視にもできる。
- **v6 修正**：GPS 更新間隔が 10 秒以上だと、通常の GPS スケジューリングが測位後に `down()` でハードスリープへ落とし、L1S 側で起こしてもすぐ寝かされていた（`run=0 cont=1 min=1 per=60s` で発覚）。L1S 受信中（常時受信、または間欠の受信時間内）は `down()` を無効化する。これがないと常時受信設定でも受信できない。

## 4. バイナリフレーム解析とMT43投稿（本線）

NMEAには災危通報本文が出ないため、AG3335Mのバイナリプロトコルから取り出す。

- `src/gps/GPS.cpp` `GPS::whileActive()`（2496行付近）：受信バイトをまず `L1s::feed(c)` に通し、バイナリフレームの一部ならNMEAパーサーへ渡さない。
- `src/gps/L1sParser.h`（新規）：フレーム解析。ヘッダ `04 24`、エスケープ0x77（XOR 0xFF）、ID/長さ（LE）、XORチェックサム、終端 `aa 44`。ID 2017（36バイト）のうち、[0]PRN・[1]メッセージタイプ・[8:]212ビットのL1Sデータフィールドを取り出す。
- `src/gps/L1s.h` `report()`：212ビットをBase64化し、`[QZSS] 海上 DC14 RC3 L1S43:<36文字>` の通常テキストメッセージとして指定セカンダリチャネルへ投稿。
  - 投稿先がセカンダリチャネルでなければ投稿しない（プライマリ汚染防止）。
  - 重複抑制：212ビットのキーで既出判定し、24時間は再投稿しない（MT43は約24秒周期で繰り返されるため必須）。
  - MT43ヘッダの妥当性チェック（RC・DC とも非ゼロのみ。**RC=7 の訓練情報も含め全て通す**。当初 RC 1〜3 のみ通していたため訓練情報が全部捨てられていた、v4 で修正）。

## 5. MT44（DCX／Lアラート）投稿

4の拡張。パーサーの受け付けをMT43のみからMT43/MT44に広げる。

- `src/gps/L1sParser.h`：`b[7]==43` → `(b[7]==43 || b[7]==44)`、PRNも渡す。
- `src/gps/L1s.h` `report(mt, prn, p)`：MT44はヘッダ形式が違うためRC/DCチェックをせず、全ゼロのヌルフレームだけ除外。`[QZSS] Lアラート(DCX) L1S44:<36文字>` で投稿。重複抑制キーはMT込みで判定。

## 6. ステータス投稿（L1SSTAT）

衛星接続状態をアプリで確認できるよう、約10分ごとに状態を投稿する。

- `src/gps/L1s.h` `tick()`：`[QZSS] L1SSTAT run=.. cont=.. usb=.. batt=.. prn=.. mt43=.. mt44=.. ago=..s ch=.. min=.. per=..s dc=.. rc=.. rej=..`（受信中か／常時受信か／USB給電／バッテリー%／直近PRN／MT43・MT44受信数／最終受信からの経過秒／投稿先チャネル番号／1回の受信時間・分／GPS更新間隔・秒／直近受信のカテゴリとRC／弾いた件数）。バッテリーは `powerStatus`（`PowerStatus.h`）から取得。
  - `ch=` はアプリで変更した投稿先チャネルがノードに反映されているかの確認用、`min=`/`per=` は設定がどう入っているかの確認用、`dc=`/`rc=`/`rej=` は「受信しているが弾いている」と「そもそも受信していない」の切り分け用（v4・v5 で追加）。
- `src/gps/GPS.cpp` `GPS::runOnce()`：`L1s::tick()` を毎回呼ぶ（内部で10分間隔に制限）。
- `report()` 側で受信数・直近PRN・最終受信時刻・直近 DC/RC・棄却数を数えている。

## 7. 長文の分割送信キュー

Meshtasticの文字数制限対策。接頭辞は `[QZSS実験]` ではなく `[QZSS]` に短縮済み。

- `src/gps/L1s.h` `postText()` / `drainOutbox()`：180バイト超のテキストは160バイトごとに分割し、`(1/2)` 番号を付けて送信キューへ。`tick()` から5秒間隔で1件ずつ送る。UTF-8の途中で切れないよう境界を調整。
- 現状の投稿文はMT43で65バイト、MT44で68バイト、L1SSTATでも約80バイトなので通常は分割されない。将来の項目追加への保険。

## 8. デバッグログ（全フレーム）

受信できているのに投稿されないのか、受信自体できていないのかを切り分けるため。

- `src/gps/L1s.h` `report()` 冒頭：重複排除・棄却の**前に**、受信した全フレームを `L1S frame mt=43 prn=185 dc=14 rc=3` の形で `LOG_INFO` 出力する。アプリのデバッグ画面（LogRadio）でそのまま見える（v6 で追加）。
- 数秒おきに出ていれば受信自体は成立していて、あとは投稿側（重複抑制・チャネル・棄却）の切り分けになる。

---

## PR分割の提案

| PR | 内容 | 依存 |
|---|---|---|
| A | 1＋2＋3（設定受け口＋PAIR有効化＋間欠受信） | なし |
| B | 4（バイナリ解析＋MT43投稿） | A |
| C | 5（MT44投稿） | B |
| D | 6（L1SSTAT） | B |
| E | 7（分割送信） | B |
| F | 8（デバッグログ） | B |

Aだけでも「T1000-EでQZSS L1S/SLASが有効になる」として独立に意味がある。Bが本命。C・D・Eは互いに独立。

上流PRで議論になりそうな点：
- 設定の正式化（マジック値 vs protobuf追加）
- 投稿形式（テキスト＋Base64 vs 専用ポート番号のバイナリ）
- チャネルへの自動投稿そのものの是非（既定オフ・セカンダリ限定・重複抑制で緩和）
- 他のQuectel系GNSS搭載機への一般化（`TRACKER_T1000_E` 限定を外せるか）

---

## GitHub 公開の段取り（Fork 先 URL が来たら）

1. Fork 元は `meshtastic/firmware`、起点はブランチではなくタグ `v2.8.2.d5f1619`。
2. Fork を Clone し、作業ブランチ（例 `l1s-t1000e`）を切る。
3. **注意（2026-12-08 時点の未整備点）**：VM 側にあるパッチは `firmware-l1s-v4.patch` までで、v5（`min=`/`per=` 追加）と v6（`down()` 無効化＋デバッグログ）の差分は WSL 側の `~/firmware` にしかない。push 前に WSL 側で `git diff` を取り直して v6 相当のパッチを確定させること。`L1s.h` 単体は VM 側にも v6 相当がある。
4. コミットは上の A〜F 単位に分割する（1 コミット＝1 機能、メッセージに「なぜ」を書く）。一括コミットにすると後から PR 単位に切り分け直す手間が増える。
5. push は本人の確認後。公開前に、設定マジック値・自動投稿・技適まわりの注意書きを README か PR 説明に入れるか決める。
6. 実機確認が済んでいない点（v6 で `run=1` になるか、デバッグ画面に `L1S frame` が数秒おきに出るか、チャネル変更が `ch=` に反映されるか）は、公開文面で「確認済み」と書かない。

## 変更履歴（実機確認で判明した点）

- v4：訓練情報（RC=7）を妥当性チェックで弾いていたのを修正。RCは全て通す。
- v6：GPS更新間隔が10秒以上だと通常スケジューリングが `down()` でハードスリープへ落とし、L1S受信中でも寝かされていた。L1S受信中は `down()` を無効化。全フレームのデバッグログも追加。
- v7：初回フレームまで60秒ごとにPAIR有効化を再送する案を試したが、PAIR066はモジュール再起動を伴い捕捉を妨げる・負荷が高いため v8 で撤回。
- v8：PAIR513（NVRAM保存）を常時送る形に戻した。実機確認中。

## 対応Androidアプリ（MeshL1S）

ファームが投稿する `L1S43:` / `L1S44:` / `L1SSTAT` を日本語に展開して表示する専用アプリ。公式公開ソース Meshtastic-Android（F-Droidフレーバー＝Googleサービス依存なしの公式ビルド種別）へのパッチとして実装している。

- パッチ：`android-l1s-full.patch`（このリポジトリに同梱）
- ベース：meshtastic/Meshtastic-Android HEAD `752addc`（VERSION_NAME_BASE 2.8.6、compileSdk 37）
- パッケージ名：`com.geeksville.mesh.l1s.fdroid.debug`、表示名「MeshL1S Debug」。正規版Meshtasticアプリと同時インストール可能。商標配慮で名前も変更。

### Android側の更新箇所

1. 設定UI：`feature/settings/.../radio/component/L1sOptions.kt`（新規）
   - T1000-E接続時のみPosition設定画面に表示。受信ON/OFF、USB給電中は常時受信、1回の受信時間、投稿先チャネルを、`gps_attempt_time` のマジック値 `0x4C53xxxx` として読み書きする。
   - 常時受信の条件（USB給電中、または1回の受信時間 ≧ GPS更新間隔）を画面に明記。
   - 直近のL1SSTATを「衛星接続状態」として表示。
2. デコーダ：`feature/messaging/.../l1s/L1sDecoder.kt`（新規）
   - メッセージ中の `L1S43:` / `L1S44:` ＋Base64 36文字を検出し、212ビットを日本語に展開。
   - MT43全12カテゴリ（緊急地震速報、震源、震度、南海トラフ、津波、北西太平洋津波、火山、降灰、気象、洪水、台風、海上）。
   - MT44（DCX）はLアラート／Jアラート／自治体情報を判別し、災害種別・深刻度・発生時刻・継続時間・指示文・対象地域を展開。
   - `L1SSTAT` も展開し、直近状態を保持する。
3. コード表：`feature/messaging/.../l1s/L1sTable00.kt`〜`L1sTable39.kt`、`DcxTable0.kt`〜`DcxTable7.kt`（新規）
   - 海域名・震央地名・自治体名・市区町村コード（約1,980件）などをazarashiの定義から生成。
   - Kotlinのメソッド上限（64KB）対策で表ごとにファイル分割し遅延初期化。洪水予報区コードはInt範囲を超えるためLongキー。
4. 表示：`feature/messaging/.../component/MessageItem.kt`
   - メッセージ本文の下にデコード結果を表示。
5. 状態保持：`core/common/.../L1sStatusStore.kt`（新規）
   - messagingとsettingsの両モジュールから参照できるようcore/commonに置いた。
6. パッケージ名・表示名：`config.properties` ほか

### APKの作成方法

前提：JDK 25（daemon JVM指定のため必須）、Android SDK（compileSdk 37はAGPが自動取得）。

```bash
git clone https://github.com/meshtastic/Meshtastic-Android.git
cd Meshtastic-Android
git apply android-l1s-full.patch
export JAVA_HOME=/path/to/jdk25
export ANDROID_HOME=/path/to/android-sdk
./gradlew :androidApp:assembleFdroidDebug -Pci=true
```

生成物：`androidApp/build/outputs/apk/fdroid/debug/androidApp-fdroid-arm64-v8a-debug.apk`（universal版・armeabi-v7a版も同時生成）。
初回は依存ダウンロード込みで10分程度（16コアWSL2実測）。2回目以降は1分弱。
