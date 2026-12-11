# みちびき L1S 受信 — 解析結果と仕様

作成: 2026-12-12
対象: SenseCAP T1000-E 内蔵 GNSS（MediaTek AG3335M）と、
M5 Unit GPS SMA（U190、AT6668）

この文書は、2種類の GPS モジュールで QZSS みちびき L1S
（災危通報 MT43 / DCX MT44）を受信させるための仕組みと仕様を
まとめたものです。主役はモジュール側です。初期状態ではどちらも
L1S を出さないため、有効化コマンド、出力形式、フレーム構造、
スリープ／追尾維持の注意、版数要件、実測結果を中心に書きます。

これらを受信して Meshtastic チャネルへ日本語投稿する実装は
[qpsk1234/firmware](https://github.com/qpsk1234/firmware) の
`l1s-develop`（T1000-E）と `l1s-c6l`（C6L+U190）ブランチです。
Meshtastic 内の動作は末尾の参考節に圧縮し、詳細は各ブランチの
README に寄せています。

English summary at the end.

実測と推定は区別して書きます。未確認のものは未確認と明記します。

---

## 1. QZSS L1S の基礎

- みちびき（QZSS）の L1S 信号は、災危通報（MT43）と
  Lアラート等の DCX（MT44）を配信する防災向けの放送です。
  測位補強の SLAS は MT47〜50 を使います。
- フレームは250ビット固定で、構成は
  `プリアンブル 0x53（8bit）+ メッセージタイプ MT（6bit）+
  データフィールド（212bit）+ CRC-24Q（24bit、多項式 0x1864CFB、初期値0）`
  です。
- 配信は4秒間隔で、MT43 と MT44 が交互に現れます。情報がない
  ときはヌルメッセージが流れます。沈黙や空行は故障ではありません。
- MT43 の本文はカテゴリごとにローテーション配信されます
  （実測では海上警報の本文が約24秒周期）。同じ内容が繰り返し
  来るため、受信側での重複排除が前提になります。逆に、間欠受信
  では緊急地震速報のような即時性が要る情報を取りこぼします。
- 訓練／試験情報（RC=7 等）も同じ形式で流れます。

モジュールごとに、L1S を有効化する方法と、250ビットフレームの
取り出し方がまったく違います。以下、モジュール別に書きます。

---

## 2. AG3335M（SenseCAP T1000-E 内蔵 GNSS）

対象実機：T1000-E 内蔵モジュール、fw V2.6.0（実測）。
ホストとは UART で接続され、NMEA とバイナリフレームが同じ線に
流れます。

### 2.1 初期状態

デフォルトでは QZSS も SLAS も無効です。Quectel の PAIR コマンド
仕様（全52コマンド）に、災危通報を直接テキストで出すコマンドは
ありません。本文は後述のバイナリフレーム2017経由で取り出します。

### 2.2 L1S 有効化コマンド（PAIR）

| コマンド | 意味 | 備考 |
|---|---|---|
| `PAIR066,1,1,1,1,1,0` | コンステレーション有効化（GPS,GLONASS,Galileo,BeiDou,QZSS,NavIC の順） | 送信後モジュール再起動。QZSS 衛星が GSV に現れる |
| `PAIR400,3` | DGPSモード=SLAS（0=なし,1=RTCM,2=SBAS,3=SLAS） | デフォルトは2（SBAS） |
| `PAIR420,1` | SLAS 衛星探索有効化 | デフォルト無効 |
| `PAIR410,1` | SBAS 衛星探索有効化 | デフォルト無効 |
| `PAIR513` | 設定を NVRAM へ保存 | 送らなければモジュール再起動で消える |
| `PAIR382` | スリープロック | 受信中の自律睡眠を止める |

実測で効いた組み合わせは上記の通りです。PAIR410 単体の効果は
未確認です。

注意点：

- PAIR066 の後はモジュールが再起動します。設定が効くまでには
  時間がかかります。
- PAIR513 で保存しないと、モジュール再起動で QZSS/SLAS 有効化が
  消えます。ただし内蔵バッテリーでバックアップ電源が残ると
  保持される場合があるため、「たまに残る」挙動に注意が必要です。
  実装では受信枠開始ごとに初期化列を再送し、最後に PAIR513 を
  送ることで、この揮発性に依存しないようにしています。

### 2.3 出力形式：バイナリフレーム2017

QZSS 追尾と SLAS を有効化すると、モジュールは1Hzでバイナリ
フレームを出力します。ID 2012（状態）と ID 2017（L1S）が対に
なって出ます。バイナリプロトコルは `04 24` ヘッダ＋エスケープ
（0x77）＋ID/長さ（LE）＋XORチェックサム＋`aa 44` 終端です。

ID 2017 のペイロード36バイトの内訳（2026-12-08 実測で確定）：

| オフセット | 内容 |
|---|---|
| [0] | PRN（例: 0xB9 = 185。0 は L1S 未捕捉時のプレースホルダ） |
| [1] | L1S メッセージタイプ（43=災危通報、44=DCX、47〜50=SLAS） |
| [2:8] | 時刻・カウンタ |
| [8:] | L1S データフィールド212ビット（MSBファースト）そのまま |

プリアンブルと CRC だけが除かれているため、標準250ビット
フレームは次のように復元できます。

```
frame = preamble(0x53, 8bit) + MT(6bit) + data(212bit) + CRC-24Q(24bit)
```

復元したフレームは既存デコーダ（azarashi 等）でそのまま読めます。
SPRESENSE が出す `$QZQSM` と212ビット完全一致を確認済みです。
実装では復元フレームを u-blox RXM-SFRBX 形式に合成して
デコーダ（QzssDcr）へ渡しています。

観測パターン（実測）：

- MT43 と MT44 が交互に現れ、間に MT47〜50（SLAS）が挟まります。
  4秒周期の L1S 配信を1Hzで拾う形です。
- MT43 本文は約24秒周期でローテーションします。
- 測位できていない間は2017ペイロードが全ゼロです
  （時刻フィールドのみ）。PRN=0 は未捕捉のプレースホルダで、
  衛星IDへ変換してはいけません。
- 実PRNは185でした。PRN→衛星ID変換は183〜192と193〜202の
  両方を1〜10へ写す形にしてあります。
- GGA 品質2（SLAS 補正適用）も確認済みです。L1S 有効化と
  SLAS 補正は同じ初期化で両立します。
- 2026-12-08 夕方、実機で MT43 海上警報の受信に成功しています。
  MT44 は現時点でヌルメッセージのみ観測です。ヌル以外の DCX が
  来たときも同じ212ビット形式と推定しています（未確認）。

### 2.4 スリープと追尾維持

ここが AG3335M 側の一番の落とし穴です。

- ホスト側の省電力スケジューリングが、GPS 更新間隔の合間に
  モジュールをハードスリープへ落とすと、L1S 受信枠の途中で
  寝てしまいます。実機では、GPS更新間隔が10秒以上だと
  受信中でも寝かされていたことを確認しました。対策は、
  L1S 受信中はホスト側の `down()`（ハードスリープ）を
  無効化することです。
- モジュール自身の自律睡眠に対しては PAIR382 のスリープロックを
  送ります。
- 初期化列は起動時の1回だけでは不十分です。モジュールが寝る／
  リセットすると QZSS/SLAS が無効なまま戻らない経路があります。
  実装では、受信枠開始ごと、能動的受信のたびに初期化列を
  再実行し、受信中に有効なフレーム2017が3分来なければ自動で
  再実行します。ただし prn=0 プレースホルダや SLAS を含む
  有効フレームが来ていれば再実行しません。追尾中の受信機を
  PAIR066 で再起動させないためです。
- 残る睡眠経路は、起動時 probe/configure、ホスト CPU の
  deep sleep（シャットダウン／低バッテリー）、設定変更、
  モジュール自身のリセットです。

受信スケジューリングの考え方：

- **間欠受信**：更新間隔ごとに設定時間だけ受信。海上警報等の
  定期情報には十分ですが、即時性が要る情報は取りこぼします。
- **常時受信**：給電中は常時。判定が設定値だけから決まる形に
  すれば、受信時間と更新間隔が等しい値でも「一瞬寝る」隙間は
  作られません（実機仕様として確認済み）。
- **能動的受信**：1/3/5/10 分の受信枠を即時開始する確認用経路。

### 2.5 電源

- 内蔵バッテリー700mAh。GNSS 常時追尾は30〜40mA級で、
  連続受信は半日〜1日弱が目安です（見積もり）。
- 実測：給電なしで常時受信扱いにしていたら、残量表示が
  2026-12-09 20:50 の61%から21:13 の50%まで下がりました
  （残量表示は直線的ではないので単純換算はできません）。
- 充電ケーブル接続で本体は自動起動し、充電しながら動作します。
  「給電時のみ常時、バッテリー時は間欠」が現実的な運用です。
  満充電で浮かせ続ける電池劣化には注意してください。
  長期常設での電池温度・劣化と、実消費電流は未確認です。

### 2.6 未確認項目（AG3335M）

- PAIR410（SBAS有効化）単体の効果
- MT44 でヌル以外の DCX が来たときのペイロード形式
  （同じ212ビット形式と推定）
- 充電しながらの長期常時受信での電池温度・劣化
- GNSS 常時 ON 時の実消費電流

---

## 3. AT6668（M5 Unit GPS SMA U190）

対象実機：M5 Unit GPS SMA（U190、AT6668＋外部アクティブ
アンテナ）。ホスト（M5Stack Unit C6L）とは Grove ケーブル直結
（C6L G5=TX → U190 RX、G4=RX ← U190 TX、5V/GND は Grove 経由）。
クロス配線は不要です。UART は115200 8N1。
アンテナを付けてから給電してください。

### 3.1 版数要件（最重要）

**U190 ファーム URANUS6 V6.3.8.0 以上が必要です。**

実測（2026-12-11夜）：

- 到着時の V6.3.2.0 では、有効化コマンドへ ACK は返りますが、
  `$GQGSV` 信号ID 4（L1S）が出ず、`$QZQSM` もゼロでした。
  測位自体は衛星30機 DGPS で良好でした。つまり「ACK が返るのに
  L1S 追尾が始まらない」版があります。
- 公式最新 V6.3.8.0 へ更新したところ、信号ID 4
  （衛星02 C/N36、07 C/N42）が出て `$QZQSM` 受信を確認しました。

版数クエリは `$PCAS06,0*1B`+CRLF →
`$GPTXT,01,01,02,SW=URANUS6,V...` です（`SW=` を部分文字列検索。
値にカンマを含みます）。HW 照会 `$PCAS06,1` には
`HW=ATGM336H` と答えます（後述の共存問題に関係します）。

更新方法は公式手順（USB-TTL 経由で GnssToolKit3 から .ubf を
書く）が確実です。あわせて、ホスト側にブリッジファーム
（USB Serial/JTAG⇔Grove UART 素通し、ボーレート変更に追随）を
一時的に書き、ブリッジ越しに GnssToolKit3 で更新する方法も
実機確認済みです。

### 3.2 L1S 有効化コマンド

AG3335M と違い、AT6668 は NMEA 形式の `$QZQSM` センテンスで
L1S フレームを出します。有効化は2段構えです。

1. **L1S 追尾**：`$PCAS04,FF`（全衛星系）。
   `$PCAS04,7F` や `$PCAS04,7` では信号ID 4 が消えます
   （実測：信号マスクが変わり、L1S 追尾が落ちます）。
2. **`$QZQSM` 周期出力**：CFG-MSG バイナリ
   `BA CE 04 00 06 01 4E 19 01 00 52 19 07 01`
   （出力ID 0x4E 0x19、115200 8N1）。
   単発要求は `BA CE 04 00 06 01 4E 19 FF FF 52 19 05 01`、
   周期停止は `BA CE 04 00 06 01 4E 19 00 00 52 19 06 01` です。

設定が電源断で消えるかは未確認のため、実装では起動毎に
`$PCAS04,FF`＋CFG-MSG 周期ON＋`$PCAS06,0`（版数ログ）を送り、
不揮発保存に頼りません。`$QZQSM` が60秒来なければ初期化を
再送します。

### 3.3 出力形式：$QZQSM

```
$QZQSM,<衛星ID 56/61>,<63桁hex>*cs
```

実測で確定した形式です（2026-12-11夜、V6.3.8.0）：

- 空行 `$QZQSM,,*44` が毎秒、電文入りは約4秒に1回出ます。
  空行はハートビートとして使えます（途切れたら初期化が
  落ちている兆候）。
- 63桁hex = 252bit（250bitフレーム＋末尾2bitパディング）。
  末尾2bitを落とせば、そのまま250ビットフレームになります。
  実サンプルでプリアンブル・MT・CRC-24Q の一致を確認済みです。
  AG3335M のような212ビットからの復元は不要です。
- 2バイト目>>2 がメッセージタイプで、実サンプルは全て MT43
  でした。MT44 が `$QZQSM` で出るかは未確認です
  （形式が同じならそのまま DCX 展開できます）。
- NMEA チェックサムも検証します。衛星ID（56/61）は
  みちびきの衛星番号で、デコード自体には影響しません。

### 3.4 標準 GPS との共存（追尾を落とさない初期化）

AT6668 側の一番の落とし穴は、ホストの標準 GPS 初期化が
L1S 追尾を落としてしまうことです。実機検証
（ブリッジファーム経由、2026-12-12）で確定したこと：

- U190 はホストのプローブで ATGM336H 経路になります
  （`HW=ATGM336H` / `SW=URANUS6,V6.3.8.0`）。
- 標準の初期化（CAS CFG-NAVX、航法システム7で QZSS を
  含まない）や、L76K 経路の設定（`$PCAS04,7`＋`$PCAS11,3`）を
  送ると L1S 追尾が落ち、`$QZQSM` が止まります。
- **再捕捉は遅い**です。共存設定に戻した直後の120秒では
  ハートビートは戻ってもデータフレームはゼロで、復帰後60秒
  でも1件だけでした。一度落とすと数分単位で効きます。
  したがって「初期化で追尾を落とさない」ことが設計の要です。
- 共存設定 `$PCAS04,FF`＋RMC/GGA のみ＋CFG-MSG `$QZQSM`
  周期ON では、GGA/RMC 毎秒（fix2、衛星25〜33機）と
  `$QZQSM` ハートビートが欠けなく両立します（120秒実測）。
  位置・時刻と L1S 受信は同じ UART で両立します。
- プローブ自体の `$PCAS03` 全停止と `PCAS06,1` は追尾に
  影響しません。
- ホスト側は、位置更新の合間も UART を読み続ける必要が
  あります。位置取得時だけ読む作りだと、その合間の
  `$QZQSM` を捨ててしまいます。
- `gps_mode` が DISABLED / NOT_PRESENT のときは L1S 受信も
  止まる結合にしています（u-blox M10 の QzssDcr と同じ）。
  U190 が付いていない／応答しない場合、プローブ失敗で位置も
  L1S も無効になります。Grove ピンを他モジュールで使っている
  場合は UART 競合します。

C6L は常時給電前提なので、間欠受信はなく常時受信です。
2026-12-12 に実機で起動確認済みです。

### 3.5 未確認項目（AT6668）

- MT44 が `$QZQSM` で出るか
- `$PCAS04,FF` / CFG-MSG 設定が電源断で消えるか
  （毎起動送信で回避済み）
- 実機での位置表示・受信・投稿の継続確認

---

## 4. 2モジュールの比較

| | AG3335M（T1000-E） | AT6668（U190） |
|---|---|---|
| 初期状態 | QZSS/SLAS 無効 | 版数により L1S 追尾しない |
| 有効化 | PAIR066/400/410/420＋PAIR513保存 | `$PCAS04,FF`＋CFG-MSG周期ON |
| 出力 | バイナリフレーム2017（1Hz） | `$QZQSM` NMEA（空行毎秒、電文約4秒） |
| フレーム | 212bit生データ→250bit復元 | 63桁hex→末尾2bit落として250bit |
| 衛星表示 | PRN（実測185、0は未捕捉） | 衛星ID 56/61 |
| 落とし穴 | ホスト省電力で受信中に寝る。設定が揮発 | 標準初期化で追尾喪失。再捕捉が数分 |
| 電源 | バッテリー700mAh、常時受信は半日〜1日弱 | 常時給電前提、常時受信 |
| MT44 | ヌルのみ観測 | 未確認 |

どちらも最終的には250ビットフレームが得られ、同じデコーダで
日本語展開できます。違いは「どう有効化し、どう取り出し、
どう追尾を維持するか」に集約されます。

---

## 5. 参考：Meshtastic 側の動作（要約）

詳細は各ブランチの README を参照してください。要点だけ書きます。

- 日本語展開・重複排除・投稿は t-miura 氏の QzssDcr
  （コード表の MIT ライセンス表記は
  `src/gps/QzssDcrCodeTables.LICENSE`）。MT43 全カテゴリ、
  MT44 は DCX 完全展開、市区町村名まで展開。送信元は仮想
  ノード「みちびき」。投稿文は改行整形（カテゴリ・発表時刻・
  `■<警報>:` 見出し・地域名1件1行、コード表にない地域は
  `地域名不明(コード1234)` と表示）、長文は `DCR (1/2)` 形式で分割。
- 投稿ポリシー：`QZSS-DCR` チャネルは自動作成せず、指定した
  セカンダリチャネルのみに投稿。指定なし（`ch 0`）は LoRa 投稿
  なし、手元表示は `l1s-cmd` チャネルのみで、チャネル0には
  出ません。重複排除はノード内の永続64件リングのみのため、
  2ノード同時受信では二重投稿になり得ます（どちらか `ch 0` で回避）。
- 設定は専用設定アプリ（T1000-E のみ、v2.4）と、`l1s-cmd`
  チャネルへのテキストコマンド（`!help` は日本語既定、
  `!l1s lang en` で英語、保存されます）の2方式で併用できます。
  LoRa 経由コマンドは既定 OFF、許可トグルはローカル投稿専用、
  リモートは対象指定 `@xxxx` 必須、MQTT 由来は常に拒否です。
- 診断 L1SSTAT はスマホ宛てのみ。切り分けの目安は
  `uart` が増えない＝モジュール無言、`f17` が増えない＝
  QZSS/SLAS 未有効化、PRN 0＝フレームは来るが未捕捉、です。
- C6L の起動クラッシュ（`heap_tlsf` assert）は QzssDcr 内の
  `static thread_local` バッファが原因で、両ブランチで修正済み、
  C6L 起動は実機確認済みです。パーティションやブートローダーの
  問題ではありませんでした。
- 技適の証明範囲と JP リージョン運用（920.5〜923.5MHz・
  13dBm）の関係は各自で確認してください。機種によって帯域・
  出力ともずれている場合があります。

---

## English summary

This document focuses on how to make each GPS module receive QZSS
Michibiki L1S (MT43 disaster reports / MT44 DCX), rather than on
Meshtastic-side behaviour. L1S frames are 250 bit
(preamble 0x53 + MT + 212-bit data + CRC-24Q), broadcast every 4 s,
with null messages when there is nothing to report.

- **AG3335M (SenseCAP T1000-E)**: QZSS/SLAS are off by default.
  Enable with PAIR066 (constellations incl. QZSS), PAIR400,3
  (SLAS), PAIR420,1, PAIR410,1, save with PAIR513, sleep-lock with
  PAIR382. The module then emits binary frame 2017 at 1 Hz; bytes
  [8:] are the raw 212-bit L1S data field, restored to a 250-bit
  frame. Verified on hardware 2026-12-08 (MT43 marine warning,
  GGA quality 2). Pitfalls: host power saving can put the module
  to sleep mid-reception, settings are volatile without PAIR513,
  and re-initialisation must not restart a tracking receiver.
  Continuous reception drains the 700 mAh battery in roughly half
  a day to a day.
- **AT6668 (M5 Unit GPS SMA U190)**: needs URANUS6 **V6.3.8.0 or
  later**; V6.3.2.0 ACKs setup but never tracks L1S (verified).
  Enable tracking with `$PCAS04,FF` and periodic `$QZQSM` output
  with CFG-MSG `BA CE 04 00 06 01 4E 19 01 00 52 19 07 01`.
  Output is `$QZQSM,<sat 56/61>,<63 hex digits>` (252 bit =
  250-bit frame + 2-bit padding; empty heartbeat every second,
  data about every 4 s). Pitfall: stock host GPS init
  (ATGM336H CAS CFG-NAVX without QZSS, or `$PCAS04,7`) drops L1S
  tracking and re-acquisition takes minutes, so init is replaced
  with `$PCAS04,FF` + RMC/GGA + CFG-MSG + `$PCAS06,0`, letting
  position/time and L1S coexist on one UART (verified 120 s).

Meshtastic side, briefly: Japanese decoding via t-miura's QzssDcr,
post only to the selected channel (none selected = no LoRa post,
local display on the `l1s-cmd` channel only, never channel 0),
persistent 64-entry dedup per node, settings via the dedicated app
or `l1s-cmd` text commands (Japanese help by default,
`!l1s lang en` for English; remote commands off by default,
local-only toggle, `@xxxx` target required, MQTT always rejected).
Still unverified: MT44 over `$QZQSM`, double-posting when both
nodes receive, and the items noted per module above.

---

## 支援 / Support

気に入ったら、開発費用の足しにお布施いただけるとうれしいです：[OFUSEで応援する](https://ofuse.me/91cfb3e9)

If you find this useful, a small donation toward development costs via [OFUSE](https://ofuse.me/91cfb3e9) would be appreciated.
