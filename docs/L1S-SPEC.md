# みちびき L1S 受信 — 解析結果と仕様（実装用）

作成: 2026-12-12
対象モジュール:

- MediaTek **AG3335M**（SenseCAP T1000-E 内蔵 GNSS、fw V2.6.0 で実測）
- **AT6668**（M5 Unit GPS SMA U190、URANUS6 V6.3.8.0 で実測）

この文書は、AG3335M で QZSS みちびき L1S（災危通報 MT43 /
DCX MT44）を、AT6668 で現状 MT43 のみ（MT44 は受信できて
いません）を受信する機能を、**プラットフォームを問わず実装できる**
ようにするための自己完結した仕様です。この文書だけを実装者（人でも
AI でも）に渡せば、UART の初期化コマンド、出力のパース、250ビット
フレームの復元、既存デコーダへの接続まで実装できることを目指します。

Meshtastic 固有の動作（チャネル投稿、設定コマンド等）は末尾の参考節に
圧縮してあります。本文はモジュール側の仕組みが主役です。

表記について:

- **実測** = 実機で確認済み。**推定** = 根拠はあるが未確認。
  **未確認** = 分かっていない。推測で埋めず、そのまま書きます。
- バイト列は16進、ビットは MSB ファースト（先頭ビットが最上位）を
  基本とします。
- 参照実装は Python 3（標準ライブラリのみ）で、掲載前にサンプル
  フレームで動作確認済みです。

English summary at the end.

---

## 1. QZSS L1S の基礎

### 1.1 信号とメッセージ

- みちびき（QZSS）の L1S 信号は防災向け放送で、主に次を配信します。
  - **MT43**: 災危通報（地震、津波、気象、海上、火山、洪水等）
  - **MT44**: DCX（Lアラート等の災害・危機管理通報）
  - MT47〜50: SLAS（測位補強）。本書の対象外ですが、受信機の出力に
    混ざって現れます。
- 配信間隔は **4秒**で、MT43 と MT44 が交互に現れるのが基本形です。
  報告すべき情報がないときは**ヌルメッセージ**が流れます。
  「何も来ない」「空行が続く」は故障とは限りません。
- MT43 の本文はカテゴリごとに**ローテーション配信**されます
  （実測では海上警報の本文が約24秒周期で繰り返し）。同じ内容が
  何度も来るため、受信側での**重複排除が前提**になります。逆に
  間欠受信では、緊急地震速報のような即時性が要る情報を取りこぼします。
- 訓練／試験情報も同じ形式で流れます（MT43 ヘッダの RC=7 等）。
  実装側で弾くかどうかは用途次第です。本書の参照実装では弾きません。

### 1.2 250ビットフレーム

L1S の1フレームは250ビット固定で、構成は次の通りです。

```
| プリアンブル 8bit | MT 6bit | データフィールド 212bit | CRC-24Q 24bit |
  bit 0..7            bit 8..13  bit 14..225              bit 226..249
```

- **プリアンブル**: `0x53`、`0x9A`、`0xC6` のいずれか（実サンプルで
  3値とも確認。衛星や時刻でどう決まるかは本書では扱いません）。
  受信側はこの3値を受理してください。自分でフレームを組み立てる
  場合は `0x53` を使えば既存デコーダに通ります（実測）。
- **MT**: メッセージタイプ（43 / 44 / 47〜50 等）。
- **データフィールド**: 212ビット。本文の符号化は MT ごとに
  仕様が別にあり、本書では扱いません（既存デコーダに任せます。§5）。
- **CRC-24Q**: 多項式 `0x1864CFB`（通常表記。実装では下位24ビットの
  `0x864CFB` を使う）、初期値0、対象は先頭226ビット
  （プリアンブル〜データフィールド末尾）。

CRC の参照実装（ビット単位、MSB ファースト）:

```python
def crc24q_bits(value, nbits=226):
    """value の下位 nbits ビットに対する CRC-24Q を返す。"""
    crc = 0
    for i in reversed(range(nbits)):
        bit = ((value >> i) & 1) ^ ((crc >> 23) & 1)
        crc = ((crc << 1) & 0xFFFFFF) ^ (0x864CFB if bit else 0)
    return crc

def check_frame(frame):
    """frame: 250ビット整数。 (妥当か, プリアンブル, MT) を返す。"""
    preamble = frame >> 242
    mt = (frame >> 236) & 0x3F
    crc = frame & 0xFFFFFF
    ok = preamble in (0x53, 0x9A, 0xC6) and crc24q_bits(frame >> 24) == crc
    return ok, preamble, mt
```

### 1.3 衛星の識別子

モジュールによって表記が違います。デコード自体には不要ですが、
ログや送信元表示で使う場合の対応は次の通りです。

| 表記 | 値 | 出所 |
|---|---|---|
| L1S PRN | 実測 185（0 は未捕捉プレースホルダ） | AG3335M フレーム2017 |
| L1C/A PRN | 193〜202（= 192 + 衛星番号1〜10） | u-blox RXM-SFRBX 等の前提 |
| CASIC 衛星ID | 実測 56 / 61 | AT6668 `$QZQSM` |

変換の実例（表示用途のみ。正確な対応表は未確認）:

- AG3335M: PRN 183〜192 と 193〜202 の両方を衛星番号1〜10へ写す
  （185 → 3）。範囲外は1に丸める。
- AT6668: 衛星ID 56〜65 を1〜10へ写す（56 → 1、61 → 6）。
  193〜202 が来たら 192 を引く。

### 1.4 全体像

どちらのモジュールでも、やることは同じ3段です。

```
[1] 有効化コマンドを送る（初期状態ではどちらも L1S を出さない）
        ↓
[2] 出力をパースして 250ビットフレームを取り出す
        ↓
[3] 既存デコーダへ渡して日本語化する（§5）
```

違いは [1] と [2] の形式だけです。以下モジュール別に書きます。

---

## 2. AG3335M（SenseCAP T1000-E 内蔵 GNSS）

ホストとは UART で接続され、NMEA センテンスとバイナリフレームが
同じ線に流れます。ボーレートはホスト側の設定に従います
（T1000-E の実装では既存の GPS UART 設定のまま使っています）。

### 2.1 初期状態（実測）

- デフォルトでは **QZSS も SLAS も無効**です。
- Quectel の PAIR コマンド仕様（全52コマンド）に、災危通報を直接
  テキストで出すコマンドはありません。本文は §2.3 のバイナリ
  フレーム2017経由で取り出します。

### 2.2 L1S 有効化コマンド（PAIR）

PAIR コマンドは NMEA 形式の ASCII です。

```
$PAIR<番号>[,<引数>...]*<チェックサム2桁hex>\r\n
チェックサム = '$' と '*' の間の全文字の XOR
```

実機で効いた初期化列は次の6コマンドです。**この順序・この間隔**で
送るのが実績のある形です（間隔は受信開始からの経過ミリ秒）。

| 時刻 | コマンド文字列（そのまま送信） | 意味 |
|---|---|---|
| +150ms | `$PAIR382,1*2E\r\n` | スリープロック（自律睡眠を止める） |
| +500ms | `$PAIR066,1,1,1,1,1,0*3B\r\n` | コンステレーション有効化。引数は GPS,GLONASS,Galileo,BeiDou,QZSS,NavIC の順で 1=有効。**送信後モジュールが再起動する** |
| +2500ms | `$PAIR410,0*23\r\n` | SBAS 衛星探索を無効化（後述） |
| +3200ms | `$PAIR420,1*21\r\n` | SLAS 衛星探索を有効化（デフォルト無効） |
| +4000ms | `$PAIR400,3*21\r\n` | DGPS モード=SLAS（0=なし,1=RTCM,2=SBAS,3=SLAS。デフォルトは2） |
| +4800ms | `$PAIR513*3D\r\n` | 設定を NVRAM へ保存 |

補足と注意:

- PAIR066 の後はモジュールが再起動するため、次のコマンドまで
  約2秒空けています。再起動中は NMEA が止まります。
- **PAIR513 を送らないと設定は揮発します**（モジュール再起動で
  QZSS/SLAS 有効化が消える）。ただしバックアップ電源が残ると
  保持される場合があり、「たまに残る」挙動になります。初期化列の
  最後に必ず PAIR513 を送り、揮発性に依存しないでください。
- PAIR410 は当初「SBAS 有効化（`PAIR410,1`）」として試しましたが、
  現在の実装は `PAIR410,0`（無効化）です。単体の効果は未確認で、
  上の列全体として実測で効いている、というのが正確なところです。
- 受信を止めるときは `$PAIR382,0*2F\r\n` でスリープロックを
  解除します（実績あり）。
- 応答は `$PAIR001,<番号>,<結果>` 形式で返ることがありますが、
  実装では応答を待たずに間隔で送っています。ACK 確認とリトライを
  入れる場合は、受信枠ごとに初期化列を再送する設計（§2.5）と
  組み合わせれば、1回落としても次の枠で効きます。

### 2.3 出力形式：バイナリフレーム2017

QZSS 追尾と SLAS を有効化すると、モジュールは **1Hz** でバイナリ
フレームを出力します。ID 2012（状態）と **ID 2017（L1S）** が対に
なって出ます（実測）。NMEA と同じ UART に混ざるため、パーサは
NMEA 行とバイナリを振り分ける必要があります。

#### 2.3.1 バイナリプロトコルの枠

```
04 24 | ID (LE 16bit) | 長さ (LE 16bit) | ペイロード | XOR | AA 44
ヘッダ                              ペイロード長    チェック
                                                    サム1バイト
```

- ヘッダは `04 24`、終端は `AA 44`。
- ID と長さはリトルエンディアン。ID 2017 = `E1 07`、ペイロード長
  36 = `24 00`。
- XOR チェックサムは、ID の先頭バイトからペイロード末尾までの
  全バイトの XOR で、**チェックサムバイト自身を含めると XOR が0**
  になる形です。
- **エスケープ**: ペイロード等に `0x77` が現れる場合、送信側は
  `77 <元のバイト XOR 0xFF>` の2バイトで送ります（受信側の
  復号規則として実績あり）。エスケープが適用されるのはヘッダの
  後からチェックサムバイトまでで、終端 `AA 44` 自体は対象外です。
  `0x77` 以外のどのバイトがエスケープされるかは未確認のため、
  受信側は「`0x77` が来たら次バイトを XOR 0xFF して取り込む」
  規則で実装してください。

#### 2.3.2 ID 2017 ペイロード36バイト

| オフセット | 内容 |
|---|---|
| [0] | PRN（例 `0xB9` = 185。**0 は L1S 未捕捉時のプレースホルダ**） |
| [1] | MT（43=災危通報、44=DCX、47〜50=SLAS） |
| [2:8] | 時刻・カウンタ（詳細未解析。使わなくてよい） |
| [8:36] | L1S データフィールド **212ビット**（MSB ファースト）。28バイトの上位212ビットが有効で、下位12ビットはパディング |

つまりプリアンブル（8bit）と CRC（24bit）だけが除かれた形で、
データ本体は無加工です。250ビットフレームは次のように復元します。

```
frame = プリアンブル 0x53 (8bit) + MT (6bit) + データ (212bit)
        + CRC-24Q (24bit, §1.2 の方法で計算)
```

復元したフレームが SPRESENSE の `$QZQSM` 出力と212ビット完全一致
すること、既存デコーダで読めることは実測済みです。

#### 2.3.3 参照実装（パーサ＋復元）

```python
class Frame2017Parser:
    """UART バイト列から (メッセージID, ペイロード) を取り出す。

    NMEA テキストが混ざっていても、04 24 ヘッダを探して同期する。
    """
    def __init__(self):
        self.buf = bytearray()
        self.esc = False
        self.state = 0  # 0: ヘッダ待ち, 1: 0x04 受信済み, 2: フレーム内

    def feed(self, data: bytes):
        out = []
        for c in data:
            if self.state == 0:
                if c == 0x04:
                    self.state = 1
                continue
            if self.state == 1:
                if c == 0x24:
                    self.buf = bytearray([0x04, 0x24])
                    self.esc = False
                    self.state = 2
                elif c != 0x04:
                    self.state = 0
                continue
            # フレーム内: 終端位置は 7 + ペイロード長（長さ判明後）
            end = 7 + self.buf[4] if len(self.buf) >= 6 else 60
            if len(self.buf) < end:
                if self.esc:
                    c ^= 0xFF
                    self.esc = False
                elif c == 0x77:
                    self.esc = True
                    continue
            self.buf.append(c)
            if len(self.buf) == 6 and (self.buf[5] != 0 or self.buf[4] > 50):
                self.state = 0
                self.buf.clear()
                continue
            end = 7 + self.buf[4]
            if len(self.buf) == end + 2:
                b = bytes(self.buf)
                self.state = 0
                self.buf.clear()
                if b[end] != 0xAA or b[end + 1] != 0x44:
                    continue
                x = 0
                for v in b[2:end]:  # チェックサム自身を含むと XOR は0
                    x ^= v
                if x != 0:
                    continue
                msg_id = b[2] | (b[3] << 8)
                length = b[4] | (b[5] << 8)
                out.append((msg_id, b[6:6 + length]))
        return out

def payload2017_to_frame(payload: bytes):
    """36バイトペイロード → (PRN, MT, 250ビットフレーム整数)。"""
    assert len(payload) == 36
    prn, mt = payload[0], payload[1]
    data = int.from_bytes(payload[8:], "big") >> (28 * 8 - 212)
    head = (0x53 << 218) | (mt << 212) | data
    return prn, mt, (head << 24) | crc24q_bits(head)
```

使い方の要点:

- `msg_id == 2017` かつ `len(payload) == 36` のものだけ処理する。
- **PRN=0 は捨てる**（未捕捉プレースホルダ。衛星IDに変換しない）。
- MT43 でデータフィールド先頭バイトの RC（上位3ビット）または
  DC（次の4ビット）が0のものは捨てる（実績のある棄却条件）。
  先頭バイト = データ212ビットの最上位8ビットで、
  `RC = byte >> 5`、`DC = (byte >> 1) & 0xF`。
- MT44 でデータが全ゼロのものは捨てる。
- MT47〜50（SLAS）は L1S 受信の生存確認には使えますが、
  デコーダへは渡しません。

### 2.4 観測パターン（実測）

- MT43 と MT44 が交互に現れ、間に MT47〜50 が挟まります。
  4秒周期の配信を1Hzで拾う形です。同じフレームが複数回
  出ることがあるため、重複排除は必須です。
- MT43 本文は約24秒周期でローテーションします。
- 測位できていない間はペイロードがほぼ全ゼロです
  （時刻フィールドのみ）。PRN=0 がその目印です。
- GGA 品質2（SLAS 補正適用）も同条件で確認済み。L1S 有効化と
  SLAS 補正は同じ初期化で両立します。
- 2026-12-08、実機で MT43 海上警報の受信に成功。MT44 は
  現時点でヌルメッセージのみ観測です。ヌル以外の DCX も同じ
  212ビット形式と推定しています（未確認）。

### 2.5 スリープと追尾維持（最大の落とし穴）

- **ホスト側の省電力が受信を殺します。** GPS 更新間隔が10秒以上
  だと、通常のスケジューリングが受信枠の途中でもモジュールを
  ハードスリープへ落としていました（実測）。対策は、L1S 受信中は
  ホスト側のスリープ遷移を無効化することです。
- モジュール自身の自律睡眠には PAIR382,1 のスリープロックを
  送ります（初期化列の先頭）。受信終了時に PAIR382,0 で解除。
- **初期化列は起動時の1回では不十分です。** モジュールが寝る／
  リセットすると、QZSS/SLAS が無効なまま戻らない経路があります。
  実績のある再送条件は次の3つです。
  1. 受信枠の開始ごと
  2. 能動的な確認受信を始めるたび
  3. 受信中に有効なフレーム2017が **3分** 来なかったとき
     （PRN=0 プレースホルダや SLAS を含む有効フレームが来て
     いれば再送しない。追尾中の受信機を PAIR066 で再起動
     させないため）
- 残る睡眠経路: 起動時プローブ、ホスト CPU の deep sleep
  （シャットダウン／低バッテリー）、設定変更、モジュール自身の
  リセット。これらで止まった場合も、上記3の再送で復旧します。

受信スケジューリングの考え方:

- **間欠受信**: 更新間隔ごとに設定時間だけ受信。定期情報には
  十分ですが、即時性が要る情報は取りこぼします。
- **常時受信**: 給電中は常時。判定を設定値だけから決まる形に
  すれば、受信時間と更新間隔が等しい値でも「一瞬寝る」隙間は
  作られません（実機仕様として確認済み）。
- **能動的受信**: 1/3/5/10分の受信枠を即時開始する確認用経路。

### 2.6 電源（T1000-E の場合）

- 内蔵バッテリー700mAh。GNSS 常時追尾は30〜40mA級（見積もり）で、
  連続受信は半日〜1日弱が目安です。
- 実測: 給電なしで常時受信扱いにしていたら、残量表示が
  2026-12-09 20:50 の61%から21:13 の50%まで低下（残量表示は
  直線的ではないため単純換算不可）。
- 充電ケーブル接続で本体は自動起動し、充電しながら動作します。
  「給電時のみ常時、バッテリー時は間欠」が現実的な運用です。
  満充電で浮かせ続ける電池劣化、長期常設での温度・実消費電流は
  未確認です。

### 2.7 未確認項目（AG3335M）

- PAIR410 単体の効果（現行列は `PAIR410,0`）
- MT44 でヌル以外の DCX が来たときのペイロード形式
  （同じ212ビット形式と推定）
- エスケープされるバイトの正確な集合（`0x77` 以外）
- 充電しながらの長期常時受信での電池温度・劣化、実消費電流

---

## 3. AT6668（M5 Unit GPS SMA U190）

AT6668 は CASIC 系モジュールで、L1S フレームを NMEA 形式の
`$QZQSM` センテンスで出します。UART は **115200 8N1**。
実績のある配線は Grove ケーブル直結（ホスト TX → U190 RX、
ホスト RX ← U190 TX、5V/GND は Grove 経由、クロス配線不要）です。
アンテナを付けてから給電してください。

### 3.1 版数要件（最重要・実測）

**U190 ファーム URANUS6 V6.3.8.0 以上が必要です。**

- V6.3.2.0 では、有効化コマンドへ ACK は返りますが、`$GQGSV`
  信号ID 4（L1S）が出ず、`$QZQSM` もゼロでした。測位自体は
  衛星30機 DGPS で良好。つまり「ACK が返るのに L1S 追尾が
  始まらない」版があります。
- V6.3.8.0 へ更新すると、信号ID 4（衛星02 C/N36、07 C/N42）が
  出て `$QZQSM` 受信を確認しました。

版数の確認方法:

```
送信: $PCAS06,0*1B\r\n
応答: $GPTXT,01,01,02,SW=URANUS6,V6.3.8.0*cs
```

- 値にカンマを含むため、フィールド分割ではなく `SW=` の部分文字列
  検索で拾ってください。
- HW 照会 `$PCAS06,1*1A\r\n` には
  `$GPTXT,01,01,02,HW=ATGM336H,...` と答えます（§3.4 の共存問題に
  関係します）。

更新方法は公式手順（USB-TTL 経由で GnssToolKit3 から .ubf を書く）が
確実です。ホスト側にブリッジファーム（USB Serial ⇔ Grove UART
素通し、ボーレート変更に追随）を一時的に書き、ブリッジ越しに
GnssToolKit3 で更新する方法も実機確認済みです。

### 3.2 L1S 有効化コマンド

有効化は2段構えです。どちらも欠けると `$QZQSM` は出ません。

**1. L1S 追尾の有効化**（ASCII、NMEA チェックサム付き）:

```
$PCAS04,FF*29\r\n
```

- `FF` は全衛星系を有効化するマスクです。
- `$PCAS04,7F` や `$PCAS04,7` では信号ID 4 が消えます（実測。
  信号マスクが変わり L1S 追尾が落ちます）。

**2. `$QZQSM` 周期出力の有効化**（CASIC バイナリ CFG-MSG）:

```
BA CE 04 00 06 01 4E 19 01 00 52 19 07 01
```

- `BA CE` ヘッダ、出力メッセージID `0x4E 0x19` が `$QZQSM` です。
- 単発要求: `BA CE 04 00 06 01 4E 19 FF FF 52 19 05 01`
- 周期停止: `BA CE 04 00 06 01 4E 19 00 00 52 19 06 01`

送信順序と再送（実績のある形）:

```
起動時: $PCAS04,FF*29\r\n
        → CFG-MSG 周期ON（上記14バイト）
        → $PCAS06,0*1B\r\n（版数ログ用）
再送条件: $QZQSM（空行含む）が60秒途絶えたら上記を再送
```

設定が電源断で消えるかは未確認のため、不揮発保存に頼らず
毎起動送ってください。この初期化は L1S 追尾を落とさないので、
途絶時の再送も安全です。

### 3.3 出力形式：$QZQSM

```
$QZQSM,<衛星ID>,<63桁hex>*<チェックサム2桁hex>\r\n
例: $QZQSM,56,53AD1E2DA10002D9D2050400000000000000000000000000000000115D5B08C*cs
空行: $QZQSM,,*44
```

実測で確定した形式です（2026-12-11夜、V6.3.8.0）:

- **空行 `$QZQSM,,*44` が毎秒**、電文入りは約4秒に1回出ます。
  空行はハートビートとして使えます（途切れたら初期化が落ちて
  いる兆候。再送条件は §3.2）。
- **63桁hex = 252ビット**で、250ビットフレーム＋末尾2ビット
  パディングです。整数として読み、**下位2ビットを落とせば**
  そのまま250ビットフレームになります。実サンプルで
  プリアンブル・MT・CRC-24Q の一致を確認済みです。
  AG3335M のような212ビットからの復元は不要です。
- MT はフレームの bit 8..13（2バイト目 >> 2 でも同じ）で読めます。
  実サンプルは全て MT43 で、2026-12-18 時点でも MT44 は
  受信できておらず、現状は MT43 のみです。**MT44 が `$QZQSM`
  で出るかは未確認**です。出れば形式は同じはずで、追加設定は不要です
  （MT 専用の有効化コマンドは存在しません）。
- NMEA チェックサム（`$` と `*` の間の XOR）を必ず検証して
  ください。
- 衛星IDは実測 56 / 61。デコードには影響しません（§1.3）。

参照実装:

```python
def parse_qzqsm(line: str):
    """$QZQSM 行 → (衛星ID, 250ビットフレーム整数)。
    空行・不正行は None。"""
    line = line.strip()
    if not line.startswith("$QZQSM"):
        return None
    body, star, cs = line[1:].rpartition("*")
    if not star or len(cs) != 2:
        return None
    x = 0
    for ch in body:
        x ^= ord(ch)
    if x != int(cs, 16):
        return None
    parts = body.split(",")
    if len(parts) != 3 or not parts[1] or not parts[2]:
        return None  # 空行ハートビート
    sat = int(parts[1])
    if len(parts[2]) != 63:
        return None
    return sat, int(parts[2], 16) >> 2  # 末尾2ビットはパディング
```

行の組み立ては通常の NMEA と同じで、`\n` 区切り、`\r` 除去、
長すぎる行は捨てて次の改行で再同期、で十分です（実績あり）。

### 3.4 標準 GPS との共存（追尾を落とさない初期化）

AT6668 側の最大の落とし穴は、ホストの標準 GPS 初期化が L1S 追尾を
落としてしまうことです。実機検証（2026-12-12）で確定したこと:

- U190 はホストのプローブで **ATGM336H 経路**になります
  （`HW=ATGM336H` / `SW=URANUS6,V6.3.8.0`）。
- 標準の初期化（CAS CFG-NAVX、航法システム7で QZSS を含まない）や
  L76K 経路の設定（`$PCAS04,7`＋`$PCAS11,3`）を送ると L1S 追尾が
  落ち、`$QZQSM` が止まります。
- **再捕捉は遅い**です。共存設定に戻した直後の120秒では
  ハートビートは戻ってもデータフレームはゼロで、復帰後60秒でも
  1件だけでした。一度落とすと数分単位で効きます。したがって
  「初期化で追尾を落とさない」ことが設計の要です。
- **共存設定** `$PCAS04,FF` ＋ RMC/GGA のみ ＋ CFG-MSG `$QZQSM`
  周期ON では、GGA/RMC 毎秒（fix2、衛星25〜33機）と `$QZQSM`
  ハートビートが欠けなく両立します（120秒実測）。位置・時刻と
  L1S 受信は同じ UART で両立します。RMC/GGA のみにする
  センテンス設定は次です。

  ```
  $PCAS03,1,0,0,0,1,0,0,0,0,0,,,0,0*02\r\n
  ```

- プローブ自体の `$PCAS03` 全停止と `$PCAS06,1` は追尾に
  影響しません。
- ホスト側は、**位置更新の合間も UART を読み続ける**必要が
  あります。位置取得時だけ読む作りだと、その合間の `$QZQSM` を
  捨ててしまいます。省電力で UART 受信を止める設計も同様です。
- UART の所有者は1つに統一してください。標準 GPS 処理と L1S
  パーサが別々に読むとバイトを取り合います。実績のある形は、
  標準 GPS が UART を所有し、全バイトを L1S パーサにも流す方式です。

### 3.5 未確認項目（AT6668）

- MT44 が `$QZQSM` で出るか（現状は MT43 のみで MT44 は
  受信できていない。出れば追加設定なしで処理可能）
- `$PCAS04,FF` / CFG-MSG 設定が電源断で消えるか
  （毎起動送信で回避済み）
- 長時間運用での受信・位置表示の継続性

---

## 4. 2モジュールの比較

| | AG3335M（T1000-E） | AT6668（U190） |
|---|---|---|
| 初期状態 | QZSS/SLAS 無効 | 版数により L1S 追尾しない（V6.3.8.0+ 必須） |
| 有効化 | PAIR382,1 → PAIR066 → PAIR410,0 → PAIR420,1 → PAIR400,3 → PAIR513（間隔付き、§2.2） | `$PCAS04,FF` ＋ CFG-MSG 周期ON（§3.2） |
| 出力 | バイナリフレーム2017（1Hz、NMEA と混在） | `$QZQSM` NMEA（空行毎秒、電文約4秒） |
| フレーム | 212bit 生データ → 250bit 復元（CRC 計算） | 63桁hex → 末尾2bit 落として250bit（CRC そのまま） |
| 衛星表示 | PRN（実測185、0は未捕捉） | 衛星ID 56/61 |
| 落とし穴 | ホスト省電力で受信中に寝る。設定が揮発 | 標準初期化で追尾喪失。再捕捉が数分 |
| 再送条件 | 受信開始ごと／3分フレームなし | `$QZQSM` 60秒途絶 |
| MT44 | ヌルのみ観測 | 受信できていない（現状 MT43 のみ） |

どちらも最終的には250ビットフレームが得られ、同じデコーダで
日本語展開できます。違いは「どう有効化し、どう取り出し、
どう追尾を維持するか」に集約されます。

---

## 5. デコーダへの接続

250ビットフレームが得られれば、本文の日本語化は既存デコーダに
任せるのが現実的です。代表的な接続方法を3つ挙げます。

### 5.1 azarashi（Python）

63桁hex文字列（250ビットフレームを左詰めで252ビット化したもの）を
そのまま渡せます。AT6668 の `$QZQSM` の hex 部分はこの形式そのもの
です。AG3335M の復元フレームは `f"{frame << 2:063X}"` で変換します。

```python
import azarashi
text = azarashi.decode(hex63, "hex")  # 日本語テキストが返る
```

実サンプル4件でデコード成功を確認済みです（§6）。

### 5.2 u-blox RXM-SFRBX 合成（C/C++ デコーダ向け）

u-blox M10 の RXM-SFRBX を入力とするデコーダ（QzssDcr 等）には、
250ビットフレームを SFRBX パケットに合成して渡せます。実績のある
形式は次の通りです（48バイト固定）。

```
B5 62 | 02 13 | 28 00 | ペイロード40バイト | CK_A CK_B
同期    class/id  長さLE=40
ペイロード:
  [0] gnssId = 5 (QZSS)
  [1] svId   = 衛星番号1〜10（§1.3 の変換。表示用途のみ）
  [2] sigId  = 1 (L1S)
  [3] freqId = 0
  [4] numWords = 8
  [5] chn = 0
  [6] version = 0
  [7] reserved = 0
  [8:40] フレーム32バイトを 4バイトワードごとにバイト逆転
         （フレームは250ビットを左詰めし、下位6ビットは0）
チェックサム: class からペイロード末尾までの Fletcher（UBX 標準）
```

参照実装:

```python
def sfrbx_packet(frame: int, sv_id: int = 1) -> bytes:
    """250ビットフレーム整数 → UBX RXM-SFRBX パケット48バイト。"""
    fb = (frame << 6).to_bytes(32, "big")  # 左詰め、下位6bitは0
    payload = bytes([5, sv_id, 1, 0, 8, 0, 0, 0])
    for w in range(8):
        payload += fb[w * 4:(w + 1) * 4][::-1]  # ワード内バイト逆転
    pkt = bytearray([0xB5, 0x62, 0x02, 0x13, 40, 0]) + payload
    a = b = 0
    for v in pkt[2:]:
        a = (a + v) & 0xFF
        b = (b + a) & 0xFF
    return bytes(pkt) + bytes([a, b])
```

### 5.3 その他のデコーダ

- SPRESENSE 向け QZQSM ライブラリ（MT43）と QZSSDCX（MT44）は、
  `$QZQSM` 形式の入力を前提にしています。AT6668 の出力はほぼ
  そのまま、AG3335M の復元フレームは63桁hex化して渡せます
  （SPRESENSE 実機での接続は未確認）。
- どのデコーダでも、**ヌルメッセージの抑制**と**重複排除**は
  呼び出し側かデコーダ側のどちらかで必ず行ってください。
  同じ本文が約24秒周期で繰り返し来ます。重複判定は
  フレーム全体のハッシュ、またはデコード済みテキストの
  ハッシュが実績のある方法です。

### 5.4 検証の順序（推奨）

1. プリアンブルが `0x53 / 0x9A / 0xC6` のいずれか
2. CRC-24Q が一致する
3. MT が期待値（43 / 44）
4. ヌルメッセージでない
5. 重複でない

AG3335M の復元フレームは CRC を自分で計算して付けているため、
2 は常に通ります（受信データ自体の正しさは保証しません）。
AT6668 のフレームは CRC がそのまま入っているため、2 が実効的な
検証になります。

---

## 6. サンプルフレーム（実測・個人情報なし）

AT6668 `$QZQSM` で受信した MT43 の63桁hexです（2026-12-11夜）。
いずれもプリアンブル・MT・CRC-24Q が一致し、azarashi で
デコードできることを確認済みです。実装のテストベクタに使えます。

```
衛星61: 9AAD1E2DA10002D9D205040000000000000000000000000000000010C610B24
        → 防災気象情報(震度) 震度4 北海道・青森県 等
衛星56: C6AD162DA100035C00005B3A2D32300A6A011C0000000000000000112731960
        → 防災気象情報(震源) 浦河沖 M5.0 等
衛星56: 53AD1E2DA10002D9D2050400000000000000000000000000000000115D5B08C
        → 防災気象情報(震度)（1件目と同一内容、プリアンブル違い）
衛星56: 9AADF62DD1800283F2507F8A101942082841AA08AD41182823500011A25A028
        → 防災気象情報(海上) 海上着氷警報・海上風警報 等
```

読み方の確認: 先頭バイトがプリアンブル（`9A` / `C6` / `53`）、
2バイト目 >> 2 = 43（MT43）、末尾2ビットはパディングです。

---

## 7. 実装チェックリストと落とし穴

### 7.1 チェックリスト

- [ ] アンテナを付けてから給電している
- [ ] （AT6668）版数が V6.3.8.0 以上か `$PCAS06,0` で確認した
- [ ] 有効化コマンドを起動毎に送っている（不揮発保存に頼らない）
- [ ] （AG3335M）初期化列の最後に PAIR513 を送っている
- [ ] （AG3335M）PAIR066 後の再起動待ち（約2秒）を入れている
- [ ] UART を位置更新の合間も読み続けている。所有者は1つ
- [ ] ホスト省電力が受信中にモジュールを寝かせない
- [ ] 標準 GPS 初期化が L1S 追尾を落とす設定を送っていない
      （AT6668: CFG-NAVX / `$PCAS04,7`、AG3335M: QZSS 無効化）
- [ ] フレーム途絶時の再送条件を入れた
      （AG3335M: 3分、AT6668: 60秒）
- [ ] PRN=0 / 空行 / ヌルメッセージを正しく捨てている
- [ ] プリアンブル・CRC・MT を検証している
- [ ] 重複排除を入れている（同じ本文が約24秒周期で来る）
- [ ] 訓練／試験情報（RC=7 等）の扱いを決めた

### 7.2 よくある落とし穴

| 症状 | 原因と対策 |
|---|---|
| ACK は返るのに L1S が出ない | （AT6668）版数が古い。V6.3.8.0+ へ更新（§3.1） |
| 最初は出るが再起動で消える | 設定が揮発。毎起動送信＋（AG3335M）PAIR513（§2.2、§3.2） |
| 受信途中で止まる | ホスト省電力がモジュールを寝かせている。受信中はスリープ無効化（§2.5） |
| 位置は取れるが L1S が出ない | 標準 GPS 初期化が追尾を落とした。初期化を差し替える（§3.4） |
| 設定を直してもすぐ戻らない | 再捕捉が数分単位。追尾を落とさない設計が要（§3.4） |
| フレームは来るが中身が空 | 未捕捉（PRN=0 / 空行）。屋外・窓際で衛星が見えるか確認 |
| 同じ警報が何度も来る | ローテーション配信の仕様。重複排除を入れる（§5.3） |
| デコーダが読めない | ビット詰めの誤り。63桁hexは末尾2bit、212bitは上位詰め（§2.3、§3.3） |

### 7.3 診断の切り分け目安

- UART バイト数が増えない → モジュール無言（電源／スリープ／配線）
- バイトは増えるが L1S フレームが来ない → 有効化できていない
  （版数、コマンド、追尾喪失）
- フレームは来るが PRN=0 / 空行のみ → 追尾できていない
  （アンテナ、設置場所、再捕捉待ち）

---

## 8. 参考：Meshtastic 側の動作（要約）

詳細は各ブランチの README を参照してください。要点だけ書きます。

- 実装は [qpsk1234/firmware](https://github.com/qpsk1234/firmware) の
  `l1s-develop`（T1000-E）と `l1s-c6l`（C6L+U190）ブランチ。
  日本語展開・重複排除・投稿は t-miura 氏の QzssDcr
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
- 診断 L1SSTAT はスマホ宛てのみ。切り分けの目安は §7.3 と同じです。
- C6L の起動クラッシュ（`heap_tlsf` assert）は QzssDcr 内の
  `static thread_local` バッファが原因で、両ブランチで修正済み、
  C6L 起動は実機確認済みです。ESP32 系で QzssDcr を使う場合は
  `thread_local` な大きな静的バッファに注意してください。
- 技適の証明範囲と JP リージョン運用（920.5〜923.5MHz・
  13dBm）の関係は各自で確認してください。機種によって帯域・
  出力ともずれている場合があります。

---

## English summary

This is a self-contained specification for receiving QZSS Michibiki
L1S (MT43 disaster reports / MT44 DCX on the AG3335M; MT43 only so
far on the AT6668, with MT44 not received) with two GPS modules, on any
platform. L1S frames are 250 bit: preamble (`0x53`/`0x9A`/`0xC6`) +
MT (6 bit) + 212-bit data field + CRC-24Q (poly `0x1864CFB`, init 0,
over the first 226 bits), broadcast every 4 s with null messages when
idle and rotation delivery of report bodies (dedup required).

- **AG3335M (SenseCAP T1000-E)**: QZSS/SLAS off by default. Send,
  with delays from reception start: `+150ms $PAIR382,1*2E`,
  `+500ms $PAIR066,1,1,1,1,1,0*3B` (module restarts),
  `+2500ms $PAIR410,0*23`, `+3200ms $PAIR420,1*21`,
  `+4000ms $PAIR400,3*21`, `+4800ms $PAIR513*3D` (NVRAM save;
  settings are volatile without it), each terminated with CRLF.
  The module then emits binary frames at 1 Hz mixed with NMEA:
  `04 24 | ID LE | length LE | payload | XOR | AA 44`, with `0x77`
  escaping (next byte XOR `0xFF`). Frame ID 2017 payload (36 bytes)
  is PRN, MT, 6-byte time/counter, then the raw 212-bit L1S data
  field (MSB first, top bits of the last 28 bytes); restore the
  250-bit frame as preamble `0x53` + MT + data + computed CRC-24Q.
  PRN 0 means no L1S lock; discard it. Pitfalls: host power saving
  sleeping the module mid-reception, volatile settings, and
  re-initialisation restarting a tracking receiver (re-send on
  reception start and after 3 minutes without any valid frame 2017).
  Verified on hardware 2026-12-08 (MT43 marine warning, GGA
  quality 2); MT44 seen only as null so far.
- **AT6668 (M5 Unit GPS SMA U190)**: needs URANUS6 **V6.3.8.0 or
  later** (check with `$PCAS06,0*1B`, search the reply for `SW=`);
  V6.3.2.0 ACKs setup but never tracks L1S (verified). Enable with
  `$PCAS04,FF*29` plus CFG-MSG periodic `$QZQSM` output
  `BA CE 04 00 06 01 4E 19 01 00 52 19 07 01`, re-sent every boot
  and after 60 s without `$QZQSM`. Output is
  `$QZQSM,<sat 56/61>,<63 hex digits>*cs` (252 bit = 250-bit frame
  + 2 pad bits; drop the low 2 bits), with an empty heartbeat line
  `$QZQSM,,*44` every second and data about every 4 s. Pitfall:
  stock host GPS init (ATGM336H CAS CFG-NAVX without QZSS, or
  `$PCAS04,7`) drops L1S tracking and re-acquisition takes minutes,
  so replace init with `$PCAS04,FF` + RMC/GGA only
  (`$PCAS03,1,0,0,0,1,0,0,0,0,0,,,0,0*02`) + CFG-MSG +
  `$PCAS06,0`, keep reading the UART between position updates, and
  let position/time and L1S coexist on one UART (verified 120 s).
  MT44 over `$QZQSM` has not been received so far (MT43 only at
  present); if it appears, no extra setup is needed.

Decoding: pass the 63-hex-digit form to azarashi (Python), or
synthesise a u-blox RXM-SFRBX packet (gnssId 5, sigId 1, 8 words,
word-wise byte reversal, Fletcher checksum) for C/C++ decoders such
as QzssDcr. Reference Python implementations and hardware sample
frames (test vectors) are included in the Japanese text above.

Meshtastic side, briefly: Japanese decoding via t-miura's QzssDcr,
post only to the selected channel (none selected = no LoRa post,
local display on the `l1s-cmd` channel only, never channel 0),
persistent 64-entry dedup per node, settings via the dedicated app
or `l1s-cmd` text commands (Japanese help by default,
`!l1s lang en` for English; remote commands off by default,
local-only toggle, `@xxxx` target required, MQTT always rejected).

---

## 支援 / Support

気に入ったら、開発費用の足しにお布施いただけるとうれしいです：[OFUSEで応援する](https://ofuse.me/91cfb3e9)

If you find this useful, a small donation toward development costs via [OFUSE](https://ofuse.me/91cfb3e9) would be appreciated.
