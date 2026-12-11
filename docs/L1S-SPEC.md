# みちびき L1S 受信 — 解析結果と仕様

作成: 2026-12-12
対象: SenseCAP T1000-E（内蔵 GNSS: MediaTek AG3335M）と、
M5Stack Unit C6L + M5 Unit GPS SMA（U190、AT6668）

この文書は、両機種で QZSS みちびき L1S（災危通報 MT43 / DCX MT44）を
受信し、Meshtastic チャネルへ日本語で投稿するカスタムファームウェアの
解析結果と現行仕様をまとめたものです。実装は
[qpsk1234/firmware](https://github.com/qpsk1234/firmware) の
`l1s-develop`（T1000-E）と `l1s-c6l`（C6L+U190）ブランチ、
設定アプリは [qpsk1234/t1000e-l1s-tool](https://github.com/qpsk1234/t1000e-l1s-tool)
（v2.4）です。

English summary at the end.

---

## 1. 共通仕様

### 1.1 日本語展開と投稿形式

日本語展開・重複排除・投稿は t-miura 氏の QzssDcr
（`src/gps/QzssDcr.cpp`＋コード表、コード表の MIT ライセンス表記は
`src/gps/QzssDcrCodeTables.LICENSE`）に寄せています。
MT43 は全カテゴリ、MT44 は DCX 完全展開、市区町村名まで展開します。
送信元は仮想ノード「みちびき」です。

投稿文は改行整形されています。カテゴリ・発表時刻（短い形式）・
警報種別見出し・地域名（1件1行）です。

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

- 1行目の `DCR` は分割・履歴判定に必要なため残しています。
  長文の分割時は `DCR (1/2)` 形式で、分割の接尾辞は末尾 ` (1/2)` です。
- 地域名がコード表にない場合は `地域名不明(コード1234)` のように
  コードも表示します。次回そのコードが分かれば、表への追加か誤読かを
  判定できます。
- 発表・発生時刻は UTC から JST へ変換します。
- 転送には他ノードとの競合回避のため最大約6秒のランダム待ちが入ります。

### 1.2 投稿ポリシー（T1000-E / C6L 共通）

- `QZSS-DCR` チャネルは自動作成しません（多くのノードが同じチャネルへ
  L1S を投稿する必要はないため）。
- 投稿先は設定で指定したセカンダリチャネルのみです。
- 指定なし（`ch 0`）の場合は LoRa へ投稿せず、手元表示は
  `l1s-cmd` チャネルのみです。チャネル0には表示・投稿されません。
  `l1s-cmd` がない場合はチャット表示なしで、画面起床・通知のみです。
  キュー済み電文も、送信時に投稿先を再確認して `ch 0` 変更後に出ません。
- 重複排除はノード内のみです。T1000-E と C6L が同時受信すると
  二重投稿になり得るため、どちらか一方は指定なしにするのが安全です。

画面のある機種（t-deck 等）では QzssDcr の元の動作を維持しています
（画面UIトグルで受信・転送を有効化、既定は両方 OFF、画面で受信を
有効化したときに `QZSS-DCR` チャネルを作成、hop_limit 0）。
T1000-E / C6L 向けの制御経路はビルド時の条件分岐で分離されています。

### 1.3 重複排除

- QzssDcr の永続キャッシュ（64件リング、`/prefs/qzss_dcr_recent.dat`）で
  重複排除します。時間では失効せず、65件目以降は古いものから押し出されます。
- 保存されるのは、展開文全体の FNV-1a 64bit ハッシュ、フレーム生バイト
  由来の48bitハッシュ（reportId）、挿入順、表示済み分割パートの
  ビットマスク、フラグ（使用中／LoRa投稿済み／表示完了／reportId有り）
  だけです。MT・DC・RC・発表時刻・本文は保存されず、既存エントリから
  警報内容は復元できません。
- Debug 有効時と能動的受信中は重複排除をバイパスし、重複していても
  再投稿します。
- 設定アプリ／コマンドからリセットできます（確認付き）。リセットは
  即座にストレージへ書き戻され、再起動しても戻りません。
- 展開文の形式を変えると指紋が変わるため、旧形式で投稿済みの警報が
  更新後に1回だけ再投稿される場合があります。

### 1.4 設定方法（2方式、併用可）

設定値は本体フラッシュの Meshtastic 設定領域に保存されます
（`PositionConfig.gps_attempt_time` のマジック値 `0x4C53xxxx` と
`gps_update_interval`）。アプリ側には保存されません。
`gps_attempt_time` は本来「GPS測位を試みる上限時間（秒、既定900秒）」で、
現在は protobuf 上 deprecated でファーム側で使われていないため、
マジック値の置き場所として間借りしています。

低16bitの割り当て：

| ビット | 意味 |
|---|---|
| bit0-6 | 1回の受信時間（分） |
| bit7 | 能動的受信時間コード下位（bit12と合わせて 0=1分、1=3分、2=5分、3=10分） |
| bit8 | USB給電中は常時受信 |
| bit9-11 | 投稿先チャネル番号 |
| bit12 | 能動的受信時間コード上位 |
| bit13 | Debug有効（重複排除無効化） |
| bit14 | 能動的受信トリガ |
| bit15 | 重複排除キャッシュ・リセットトリガ |

bit7/bit12/bit15 はトリガ送信時のみ立て、ファームウェアが消費して
消すため、保存される設定は元のレイアウトに戻ります。
旧アプリ＋新ファームでは従来通り1分枠ですが、新アプリ＋旧ファームでは
3分以上を選ぶと解釈がずれるため、両方一緒に更新してください。

方式1: **専用設定アプリ**（T1000-E のみ、v2.4）。BLE で接続し、
有効／無効、USB常時、監視間隔、投稿先、能動的受信（1/3/5/10分）、
Debug、重複排除リセット、受信状態・衛星情報、受信／Debugログを扱います。

方式2: **`l1s-cmd` チャネルへのテキストコマンド**（T1000-E / C6L）。
公式アプリでセカンダリチャネル `l1s-cmd` を作成し（PSK は自分で決めた
ランダムなもの。自動作成されません）、そのチャネルへ投稿します。
通常チャネルでの会話には反応しません。

| コマンド | 意味 |
|---|---|
| `!help` / `!l1s help` | 機能説明を表示（既定は日本語） |
| `!l1s ?` | 現在の設定を表示 |
| `!l1s on` / `!l1s off` | L1S 受信の有効／無効 |
| `!l1s min <0-120>` | 受信時間（分。0 で無効）※T1000-Eのみ |
| `!l1s per <秒>` | GPS 更新間隔（0 で既定値）※T1000-Eのみ |
| `!l1s usb on\|off` | USB 給電中は常時受信 ※T1000-Eのみ |
| `!l1s ch <0-7>` | 投稿先チャネル番号（0 で投稿なし） |
| `!l1s dbg on\|off` | Debug（重複排除の無効化） |
| `!l1s act [1\|3\|5\|10]` | 能動的受信（分）※T1000-Eのみ |
| `!l1s reset` | 重複排除キャッシュのリセット |
| `!l1s remote on\|off` | LoRa 経由コマンドの許可（既定 OFF） |
| `!l1s lang ja\|en` | 応答言語（既定 `ja`、保存されます） |
| `!l1s @xxxx <コマンド>` | 対象ノード指定（ノード番号の下位4桁） |

- 接続中のスマホからの投稿（ローカル）は常時受け付け、コマンドと応答は
  LoRa へ送信されません（スマホ宛てのみ）。
- LoRa 経由（リモート）のコマンドは、`!l1s remote on` で許可したときだけ
  受け付けます。許可の ON/OFF 自体はローカル投稿でのみ変更でき、
  リモートから許可を有効化することはできません。リモートの
  ブロードキャストには対象指定 `@xxxx` が必須で、MQTT 由来の
  パケットは常に拒否し、5秒に1回までです。応答は同じチャネルへ返します。
- リモート許可フラグと言語設定は本体の `/prefs/l1s_cmd.dat` に保存されます。
- 応答言語はヘルプ・使い方・エラー文など応答全体に適用されます
  （災危通報本文は従来通り日本語展開）。
- **注意**：`l1s-cmd` の PSK が漏れると、リモート許可中は到達範囲内の
  誰でも設定を変更できます（常時受信にしてバッテリーを枯らす等）。
  対象指定 `@xxxx` は事故防止で認証ではありません。PSK は推測できない
  ものにし、このチャネルの MQTT uplink/downlink は無効にしてください。
  使わないときは `!l1s remote off` に戻すのが安全です。

### 1.5 診断

診断（config ack と L1SSTAT）はチャネルへ投稿せず、接続中のスマホ宛て
のみに送ります。L1SSTAT は能動的受信の1分枠では終了時に1回、
それより長い枠では毎分1回で、見えた PRN、直近MT、MT43/MT44 数、
`uart=`（パーサへ入った UART バイト数）、`f17=`（有効フレーム2017数）、
`bad=`（チェックサム／終端エラー）、`sats=`／`fix=`（GGA の衛星数・
測位品質）、`remain=`（残り秒）を含みます。

切り分けの目安（T1000-E）：`uart` が増えない＝モジュール無言
（電源／スリープ）、`uart` は増えるが `f17` が増えない＝NMEAのみで
QZSS/SLAS 未有効化、`f17` は増えるが PRN 0＝フレームは来ているが
L1S 未捕捉（環境要因）。

---

## 2. T1000-E（AG3335M）

ブランチ `l1s-develop`。ベースは公式 `develop` に t-miura 氏の
`test/jp-tester-261209` と `test/jp-tester-261202-QZSS-DCR` を merge。
受信部はタグ `v2.8.2.d5f1619` ベースの `l1s-t1000e` ブランチから移植した
自前実装です。ビルドは `pio run -e tracker-t1000-e`。
対応する版の組み合わせは Firmware l1s-develop 20261212 uf2 ＋
設定アプリ v2.4 です。

### 2.1 解析結果：フレーム2017

AG3335M（fw V2.6.0）は、QZSS 追尾と SLAS を有効化すると、1Hz で
バイナリフレーム（ID 2012=状態、ID 2017=L1S）を出力します。
ID 2017 のペイロード36バイトの内訳：

| オフセット | 内容 |
|---|---|
| [0] | PRN（例: 0xB9 = 185。0 は L1S 未捕捉時のプレースホルダ） |
| [1] | L1S メッセージタイプ（43=災危通報、44=DCX、47〜50=SLAS） |
| [2:8] | 時刻・カウンタ |
| [8:] | L1S データフィールド212ビット（MSBファースト）そのまま |

プリアンブルと CRC だけが除かれているため、標準フレームは
`preamble 0x53（8bit）+ MT（6bit）+ data（212bit）+ CRC-24Q（24bit）`
で復元できます（CRC-24Q: 多項式 0x1864CFB、初期値0）。
復元した250ビットフレームを u-blox RXM-SFRBX 形式に合成して
QzssDcr へ渡します。SPRESENSE の `$QZQSM` と212ビット完全一致を
確認済みで、2026-12-08 夕方に実機で MT43 海上警報の受信・投稿に
成功しています。GGA 品質2（SLAS 補正適用）も確認済みです。

観測パターン：MT43 と MT44 が交互に現れ、間に MT47〜50（SLAS）が
挟まります（4秒周期の L1S 配信を1Hzで拾う形）。MT43 本文は約24秒
周期でローテーションします。測位できていない間は2017ペイロードが
全ゼロです。訓練情報（RC=7）も含め RC は全て通します。
PRN→衛星ID変換は実PRN185に合わせてあります（183〜192と193〜202の
両方を1〜10へ）。

### 2.2 PAIR 制御

AG3335M はデフォルトでは QZSS も SLAS も無効です。有効化には
以下が必要です（Quectel の PAIR コマンド仕様に災危通報を直接出す
コマンドはなく、本文はフレーム2017経由で取り出します）。

| コマンド | 意味 | 備考 |
|---|---|---|
| `PAIR066,1,1,1,1,1,0` | コンステレーション有効化（GPS,GLONASS,Galileo,BeiDou,QZSS,NavIC） | 送信後モジュール再起動 |
| `PAIR400,3` | DGPSモード=SLAS（0=なし,1=RTCM,2=SBAS,3=SLAS） | デフォルトは2 |
| `PAIR420,1` | SLAS衛星探索有効化 | デフォルト無効 |
| `PAIR410,1` | SBAS衛星探索有効化 | デフォルト無効 |
| `PAIR513` | 設定をNVRAMへ保存 | 送らなければモジュール再起動で消える |
| `PAIR382` | スリープロック | 受信中の自律睡眠を止める |

受信枠開始ごとに PAIR 初期化列を再送します（RTC_INT 起床パルス＋
段差送信、最後に PAIR513）。能動的受信を押すたびにも再実行し、
受信中に有効なフレーム2017が3分来なければ自動で再実行します
（prn=0 プレースホルダや SLAS を含む有効フレームが来ていれば
再実行しないので、追尾中の受信機を再起動させることはありません）。

### 2.3 受信スケジューリング

- **間欠受信**：GPS 更新間隔ごとに、設定した受信時間（分）だけ受信します。
  災危通報はローテーション配信なので、緊急地震速報のような即時性が
  要る情報は取りこぼします。海上警報等の定期情報には十分です。
- **常時受信**：「USB給電中かつ USB常時 ON」または
  「受信時間（分×60秒）≧ GPS更新間隔」で常時受信扱いになります。
  等しい値（例 min=10、per=600s）でも、時間計算の差分で一瞬
  Sleep に入る隙間はありません（判定は設定値だけから決まる静的な述語）。
- **能動的受信**：設定アプリ／コマンドで 1/3/5/10 分の受信枠を即時開始。
  枠内は重複排除をバイパスし、診断は枠の最後／毎分にスマホ宛てのみ。
- L1S 受信中は `down()`（ハードスリープ）を無効化します。GPS更新間隔が
  10秒以上だと通常スケジューリングが受信枠の途中で寝かせていたためです。
  残る睡眠経路は、起動時 probe/configure、CPU deep sleep
  （シャットダウン／低バッテリー）、設定変更、モジュール自身の
  リセット／睡眠で、PAIR 再初期化で「有効化され直さない」経路は
  塞がれています。
- 設定保存は即時反映で再起動しません。L1S tick はメインループから
  1秒ごとに駆動します。

### 2.4 バッテリー

- 内蔵バッテリー 700mAh。GNSS 常時追尾は30〜40mA級で、連続受信は
  半日〜1日弱が目安です。
- 実測：給電なしで常時受信扱いにしていたら、残量表示が
  2026-12-09 20:50 の61%から21:13 の50%まで下がりました
  （残量表示は直線的ではないので単純換算はできません）。
- 運用案は「給電時は常時、バッテリー時は間欠」です。充電ケーブル
  接続で本体は自動起動し充電しながら動作しますが、満充電で浮かせ
  続ける電池劣化に注意してください。

### 2.5 未検証項目（T1000-E）

- 指定チャネルへの日本語投稿と C6L 等での受信表示（海上警報の
  受信・投稿自体は実機確認済み）
- Debug 時の重複再投稿、能動的受信での実受信（捕捉）
- 新 JP プロファイル（帯域分割、922.3MHz）で旧ファームの C6L と
  通信できるか。JP は 920.5〜923.5MHz・13dBm・既定 LongFast のまま
  ですが、使えるプリセットの制限（LongSlow 等は退役）、0.2MHzグリッド、
  JapanTxHook（キャリアセンス等）が入っています。元の LongFast と
  合わせる場合は LoRa 設定の固定化が必要です
- t-deck ビルドのコンパイル確認

---

## 3. Unit GPS U190（AT6668）＋ C6L

ブランチ `l1s-c6l`（`l1s-develop` から分岐）。M5Stack Unit C6L に
M5 Unit GPS SMA（U190、AT6668＋外部アクティブアンテナ）を Grove
直結します。ビルドは `pio run -e m5stack-unitc6l`、書き込みは
Windows で `device-update.bat -f <更新用bin> -p COMx`（設定保持）。
C6L は常時給電前提なので間欠受信はなく常時受信です。
2026-12-12 に実機で起動確認済みです。

### 3.1 配線と版数要件

- Grove ケーブル直結（C6L G5=TX → U190 RX、G4=RX ← U190 TX、
  5V/GND は Grove 経由で供給）。クロス配線は不要です。
  UART は115200 8N1。アンテナを付けてから給電してください。
- **U190 ファーム版数要件：URANUS6 V6.3.8.0 以上**が必要です。
  到着時の V6.3.2.0 では、設定コマンドへ ACK は返りますが
  `$GQGSV` 信号ID 4（L1S）が出ず `$QZQSM` もゼロでした
  （測位自体は衛星30機 DGPS で良好）。公式最新 V6.3.8.0 へ更新した
  ところ、信号ID 4（衛星02/07）と `$QZQSM` 受信を確認しました。
- 更新方法は公式手順（USB-TTL 経由で GnssToolKit3 から .ubf を書く）が
  確実です。あわせて、C6L 自体にブリッジファーム（USB Serial/JTAG⇔
  Grove UART 素通し、ボーレート変更に追随）を一時的に書き、
  ブリッジ越しに GnssToolKit3 で更新する方法も実機確認済みです
  （設定保持のまま app0 のみ書き換える方式）。
- 版数クエリは `$PCAS06,0*1B`+CRLF →
  `$GPTXT,01,01,02,SW=URANUS6,V...`（`SW=` を部分文字列検索。
  値にカンマを含みます）。起動時に版数をログへ出します
  （`AT6668 firmware: SW=URANUS6,...`）。

### 3.2 解析結果：$QZQSM 形式

```
$QZQSM,<衛星ID 56/61>,<63桁hex>*cs
```

- 空行 `$QZQSM,,*44` が毎秒、電文入りは約4秒に1回出ます。
- 63桁hex = 252bit（250bitフレーム＋末尾2bitパディング）。
  末尾2bitを落として250bitフレーム化し、RXM-SFRBX 合成で QzssDcr へ
  渡します（実サンプルでプリアンブル・MT・CRC-24Q 一致を確認済み）。
- 2バイト目>>2 がメッセージタイプで、実サンプルは全て MT43 でした。
- NMEA チェックサムも検証します。衛星ID（56/61）→svId変換は
  仮想ノード名用で、デコードには影響しません。

有効化コマンド：

- L1S 追尾：`$PCAS04,FF`（全衛星系）。`$PCAS04,7F` や `$PCAS04,7` では
  信号ID 4 が消えます。
- `$QZQSM` 周期出力：CFG-MSG
  `BA CE 04 00 06 01 4E 19 01 00 52 19 07 01`
  （出力ID 0x4E 0x19、115200 8N1）。
- 起動毎に `$PCAS04,FF`＋CFG-MSG 周期ON＋`$PCAS06,0` を送ります
  （設定の不揮発保存に頼りません）。`$QZQSM` が60秒来なければ
  初期化を再送します。

### 3.3 標準 GPS との共存

Grove UART は標準 GPS サブシステムが所有し、U190 の NMEA で
ノード位置・時刻を取得します。同じ UART に流れる `$QZQSM` を
`GPS::whileActive()` で横取りして `src/gps/At6668L1s.cpp` の
パーサへ渡します。位置更新の合間も UART を読み続けるため、
位置更新間隔を長くしても L1S 受信は途切れません。

実機検証（ブリッジファーム経由、2026-12-12）で確定したこと：

- U190 はプローブで ATGM336H 経路になります
  （`HW=ATGM336H` / `SW=URANUS6,V6.3.8.0`）。
- 標準の初期化（CAS CFG-NAVX、航法システム7で QZSS を含まない）や
  L76K 経路の設定（`$PCAS04,7`＋`$PCAS11,3`）を送ると L1S 追尾が
  落ち、`$QZQSM` が止まります。再捕捉には数分かかります
  （共存設定に戻した直後の120秒ではハートビートは戻っても
  データフレームはゼロで、復帰後60秒でも1件だけでした）。
- 共存設定 `$PCAS04,FF`＋RMC/GGA のみ＋CFG-MSG `$QZQSM` 周期ON では、
  GGA/RMC 毎秒（fix2、衛星25〜33機）と `$QZQSM` ハートビートが
  欠けなく両立します。
- そのためこのビルドでは初期化を共存設定に差し替え、起動時も
  再送時も L1S 追尾を落とす設定は送りません。プローブ自体の
  `$PCAS03` 全停止と `PCAS06,1` は追尾に影響しません。
- `gps_mode` が DISABLED / NOT_PRESENT のときは L1S 受信も止まります
  （u-blox M10 の QzssDcr と同じ結合）。位置設定で GPS モードが
  有効になっていることを確認してください。
- U190 が付いていない／応答しない場合、標準 GPS プローブ失敗で
  位置も L1S も無効になります。Serial モジュールを Grove ピンで
  有効化している場合は UART 競合します。

### 3.4 設定と投稿

- 設定は `l1s-cmd` チャネルへのコマンド投稿で賄います（1.4節）。
  C6L で使えるのは `!help`、`!l1s ?`、`!l1s on|off`、`!l1s ch <0-7>`、
  `!l1s dbg on|off`、`!l1s reset`、`!l1s remote on|off`、
  `!l1s lang ja|en`、`!l1s @xxxx <コマンド>` です
  （`min`/`per`/`usb`/`act` は常時給電・常時受信のため使えません）。
  既定は受信 OFF なので、まず `l1s-cmd` チャネルを作成して
  `!l1s on` してください。
- 投稿ポリシーは T1000-E に揃えています（1.2節）。
- C6L ビルドでは `HAS_QZSS_DCR=1` を正式化しています。

### 3.5 thread_local クラッシュと修正（2026-12-12）

C6L で更新用 bin を書くと、起動後約1.4秒で
`assert failed: block_locate_free heap_tlsf.c:476` の再起動ループに
なりました。切り分けの結果：

- パーティション（16MB構成、app0 0x640000）と otadata（app0選択）は
  正常で、書き込みも Hash verified。初期化は不要でした。
- ブートローダー＋パーティションテーブルを一緒に書いても同じ assert
  が続き、ブートローダー不一致説は外れました。
- L1S 無効版（素の develop 系）は起動し、QzssDcr のみ版は起動不可。
  原因は QzssDcr 有効化でした。
- 本命は `appendDcrRegions` の `static thread_local char unknown[80][48]`
  （コードベースで唯一の `thread_local`。「地域名不明(コード…)」表示で
  導入）で、テンプレート実体化で `.tbss` が15,360バイトあり、
  ESP32-C6 ではグローバルコンストラクタ実行時のヒープ確保で
  assert に当たっていました。スタック上の48バイト1つに置き換えたら
  `.tbss` は消え、C6L の起動を確認しました。表示内容は変わりません。
- 同じ修正は `l1s-develop` にも反映済みです（T1000-E では問題は
  出ていませんでしたが、ESP32系の画面機種でも起きる可能性があったため）。

### 3.6 未検証項目（C6L+U190）

- MT44 が `$QZQSM` で出るか（形式が同じならそのまま DCX 展開されます）
- T1000-E と同時受信時の二重投稿（どちらか `ch 0` で回避可能）
- 実機での位置表示・受信・投稿の継続確認

---

## 4. 技適について

技適の証明範囲と JP リージョン運用の関係は各自で確認してください。
参考までに、証明範囲と JP 既定（920.5〜923.5MHz・13dBm）は
機種によって帯域・出力ともずれている場合があります。

---

## English summary

This fork receives QZSS Michibiki L1S disaster reports (MT43) and DCX
(MT44) and posts them in Japanese to a Meshtastic channel, using
t-miura's QzssDcr decoder. Two receivers are supported:

- **SenseCAP T1000-E** (`l1s-develop` branch): the built-in AG3335M
  GNSS is enabled for QZSS/SLAS with PAIR commands (066/400/410/420,
  saved with PAIR513, sleep-locked with PAIR382). It emits binary
  frame 2017 at 1 Hz; bytes [8:] are the raw 212-bit L1S data field,
  restored to a 250-bit frame and fed to QzssDcr. Reception is
  intermittent / continuous / on-demand (1/3/5/10 min), configured
  from the dedicated settings app (v2.4) or `l1s-cmd` channel
  commands. Continuous reception drains the 700 mAh battery in
  roughly half a day to a day.
- **M5Stack Unit C6L + Unit GPS SMA U190 / AT6668** (`l1s-c6l`
  branch): straight Grove cable, 115200 8N1. The U190 needs URANUS6
  **V6.3.8.0 or later** (V6.3.2.0 ACKs setup but never tracks L1S).
  `$QZQSM,<sat 56/61>,<63 hex digits>` lines (252 bit = 250-bit frame
  + 2-bit padding; empty heartbeat every second, data about every
  4 s) are hooked from the standard GPS UART, so node position/time
  and L1S reception coexist. The stock ATGM336H init (CAS CFG-NAVX
  without QZSS) drops L1S tracking and re-acquisition takes minutes,
  so init is replaced with `$PCAS04,FF` + RMC/GGA + CFG-MSG periodic
  `$QZQSM` + `$PCAS06,0`, and nothing that drops tracking is ever sent.

Common policy: no auto-created `QZSS-DCR` channel; post only to the
selected channel; none selected (`ch 0`) = no LoRa post and local
display on the `l1s-cmd` channel only (never channel 0). Dedup is a
persistent 64-entry ring per node. Posts are line-oriented
(category, issued time, `■<warning>:` headings, one region per line;
unlisted codes shown as `地域名不明(コード1234)`), split as
`DCR (1/2)` when long, from a virtual node named 「みちびき」.
Settings can also be changed with `l1s-cmd` text commands
(`!help` Japanese by default, `!l1s lang en` for English, persisted);
remote (LoRa) commands are off by default, the toggle is local-only,
remote broadcasts must name their target with `@xxxx`, and
MQTT-origin packets are always rejected.

A boot-loop on C6L (`heap_tlsf` assert in global constructors) was
traced to a `static thread_local` buffer in QzssDcr and fixed on both
branches; C6L boot is verified on hardware. Still unverified: MT44
over `$QZQSM`, double-posting when both nodes receive, and some
on-hardware posting/display paths noted above.

---

## 支援 / Support

気に入ったら、開発費用の足しにお布施いただけるとうれしいです：[OFUSEで応援する](https://ofuse.me/91cfb3e9)

If you find this useful, a small donation toward development costs via [OFUSE](https://ofuse.me/91cfb3e9) would be appreciated.
