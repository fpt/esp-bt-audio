# DevKitC ベースボードの共通部分

ESP32-DevKitC を挿して使うベースボード（devkitc-pcm、devkitc-pcm-lm、devkitc-pcm-max）に共通する部分をまとめる。電池、昇圧 5V、アナログ電源（VDDA）、電源ラッチ、ボタン、LED、Grove、DevKitC のソケット。
オーディオ部（DAC とアンプ）は基板ごとの文書に書く（`devkitc_pcm5100_plan.md`）。

- 電池と DevKitC の挿し方は `single_board_plan.md`（devkitc-tad）を元にした。devkitc-tad は昇圧が 3.3V で、DevKitC の 3V3 ピンに入れる点が違う（2 章）。
- この文書は、PT8211 ＋ LM4881 版のベースボード devkitc-pt の検討（`devkitc_pt8211_plan.md`、2026-12-02）から、共通部分だけを残したもの（2026-12-17）。devkitc-pt は使わなくなり、PCM5100A 版に移った。`devkitc-pt/` と、PT8211 ／ LM4881 ／ ポットの検討は git の履歴に残っている。
- 4.3 の番号は回路図のテキスト（「devkitc_pt8211_plan 4.3」）から参照されているので変えない。

参照した資料（リポジトリの外、`../resources/`）:

- `tps61023.pdf`、`esp32_devkitc_v4-sch.pdf`（`single_board_plan.md` と同じ）

## 1. 構成

```
電池 ── 逆接続保護 ── TPS61023 ── 5V ──┬── DevKitC の 5V ピン（EXT_5V）── AMS1117 ── 3V3（ESP32、ロジック）
（単 3 × 2）                            │
                                        └── フェライト ── LDO（3.3V）── VDDA ── オーディオ部（DAC、アンプ）
DevKitC ── I2S（BCK、WS、DIN）──> DAC
```

- ESP32-DevKitC-32E ／ DevKitC-VE をピンソケットに挿す（`single_board_plan.md` 4 章）
- 電池の接続（JST PH、逆接続保護）、電源ボタンとラッチ、電池電圧の分圧、BT ボタンは devkitc-tad と同じ
- 昇圧 IC（TPS61023）とインダクタ（SWPA4030S2R2MT）も devkitc-tad と同じ

## 2. devkitc-tad との違い

| 項目 | devkitc-tad | DevKitC ベースボード（この文書） |
|---|---|---|
| 昇圧の出力 | 3.3V | 5V |
| DevKitC への給電 | 3V3 ピン（J2-1） | 5V ピン（J2-19、EXT_5V） |
| アナログ電源 | 3.3V をフェライトで分ける | 5V からフェライトと LDO で 3.3V（VDDA）を作る |
| LED | 12 個のチャーリープレクシング | 2 個（赤、黄） |
| DevKitC のソケットの穴 | ジグザグ（検品でソケットなしで挿すため） | 基板による（3 章） |

## 3. DevKitC のソケット

U1（`MyLibrary:Espressif_ESP32-DevKitC-32E`、38 ピン。1〜19 が J2、20〜38 が J3）。

| フットプリント | 穴 | 使う基板 |
|---|---|---|
| `MyLibrary:Espressif_ESP32-DevKitC_Socket_2x19_P2.54mm_Locking` | ジグザグ（±0.127mm）、穴 1.016mm。ソケットなしで DevKitC を挿して接触させるつもりだったが、秋月の DevKitC は挿さらなかった（下） | devkitc-pcm、devkitc-pcm-lm、devkitc-pcm-max |
| `MyLibrary:Espressif_ESP32-DevKitC_Socket_2x19_P2.54mm` | まっすぐ、穴 1.0mm。ピン名のシルクは 0.3mm、ピン列の間に部品を置けるようにコートヤードを分けた | main-lite（DevKitC と同じピン配置の側） |

- どちらもピン名のシルクと、アンテナの下の銅箔禁止エリア（Antenna）を持つ

**秋月の DevKitC はジグザグの穴に直接挿さらない（2026-12-17、devkitc-pcm-max で確認）。** 買ったのは秋月の [115673] ESP32-DevKitC-32E（<https://akizukidenshi.com/catalog/g/g115673/>）。箱入りで、ピンヘッダははんだ付け済みで届く。ところが 2 列のピンヘッダが平行でなく、先に行くほど外に開いていたため、ジグザグの穴に入らなかった。結局 1 × 19 のピンソケットを 2 本はんだ付けして挿した。

- ベースボードには、ピンソケット（A1 の 105779 を 19 ピンずつに切る）を付ける前提にする。ジグザグの穴は、ソケットをはんだ付けするときに保持しやすい、という効果だけになる
- ピンヘッダが付いた状態で届く DevKitC は、列の間隔が 25.4mm ちょうどとは限らない。ソケットなら足が少し開いていても挿さる
- 自分でピンヘッダを付ける基板（main-lite など）は、ベースボードのソケットに挿した状態ではんだ付けすると、2 列が平行になる

**付属のピンヘッダは太く、ソケットから抜きにくい。** はんだ付け済みのピンヘッダは細い角ピンではないようで、ピンソケットに挿すときつく、抜くのが固い。

- 抜くときに DevKitC の端を持ってこじらない。ESP32-WROOM-32E のアンテナ部は DevKitC の基板の一端から突き出していて、DevKitC の基板より薄いので、力を掛けると壊れるおそれがある
- 両方の列を少しずつ交互に持ち上げて抜く。アンテナ側を持たない
- 抜き差しが多い用途（検品、ファームウェアの試験）では、細い角ピンのヘッダが付いた DevKitC か、自分でピンヘッダを付けた DevKitC を使うほうがよい（ピンの太さはまだ測っていない）
- ピン列の間隔は 25.4mm（`single_board_plan.md` と同じく未確認）

## 4. 電源

### 4.1 なぜ 5V にするか

| 案 | 内容 | 判断 |
|---|---|---|
| 昇圧 3.3V → LDO 3.0V | LDO の余裕が 0.3V しかない | 採らない |
| 昇圧 3.3V をアナログ部に直接 | DAC の出力に電源のノイズが乗る。昇圧のリップルが音に乗るおそれがある | 採らない |
| **昇圧 5V → LDO 3.3V** | LDO の余裕が 1.7V あり、リップル除去比を仕様どおりに使える | **採る** |

### 4.2 5V にすることで変わること

| 項目 | 内容 |
|---|---|
| 電池の持ち | ESP32 の電流が DevKitC の AMS1117 を通り、5V と 3.3V の差がすべて熱になる。電池から見た電力は約 1.5 倍。単 3 で 8 時間前後の見込み（devkitc-tad）が 5 時間前後になる。micro:bit の電池ボックス（単 4）ではその半分 |
| 電池の電流 | Bluetooth の送信時のピークで、電池側が 1.5A 程度になる（5V × 0.5A ÷ 効率 0.85 ÷ 2.0V）。TPS61023 とインダクタの定格には収まる。アルカリ電池では電圧降下が大きくなるので、実機で確かめる（要確認） |
| DevKitC の使い方 | 5V ピンに入れるのは DevKitC の本来の使い方。3V3 ピンへ外から入れたときの逆流（CP2102N、AMS1117）を考えなくてよい |
| DevKitC の電源 LED | 5V 側にあるので、動作中は常に点く（2k、約 1.5mA） |
| 昇圧のノイズの確認 | Adafruit MiniBoost 5V（TPS61023）が改造なしで使える |

### 4.3 回路

| 項目 | 値 | 備考 |
|---|---|---|
| 昇圧 IC | TPS61023（C919459） | devkitc-tad と同じ。出力は最大 5.5V |
| インダクタ | SWPA4030S2R2MT（C36409） | devkitc-tad と同じ |
| FB の抵抗 | R5 750k ／ R6 100k で 5.06V（0.595V × (1 ＋ 7.5)） | Basic にある値かは未確認。Adafruit の基板は 5.2V（要確認） |
| フィードフォワードのコンデンサ | C10、FB の上側の抵抗と並列に 220pF（ゼロを 1kHz に置く） | 出力容量が 40µF を超える場合。DevKitC 側の容量と合わせて判断する（要確認） |
| 出力容量 | 22µF を IC の直近 | |
| DevKitC への接続 | +5V を J2-19（EXT_5V）へ。C12（22µF）＋ C13（0.1µF）をピンの近くに | 3V3 ピン（J2-1）には電源を入れない |
| ベースボードの 3V3 | ボタンのプルアップ、Grove の VCC などのロジックは、DevKitC の 3V3 ピン（J2-1）から取る | VDDA とは別の電源にする |
| アナログ電源 | +5V → FB1（GZ1608D601TF、C1002）→ VDDA_F → LDO（3.3V）→ VDDA | 昇圧の高周波のリップルは LDO では落ちにくいので、フェライトは残す |
| LDO | LP5907MFX-3.3（U4、SOT-23-5、JLCPCB で実装）。EN は IN につなぐ（5V が出ている間だけ動く） | devkitc-pt は NJM2884U1-33（SOT-89-5、手はんだ）だった |
| VDDA の容量 | LDO の入力に C23 1µF、出力に C14 10µF。各 IC の電源ピンの直近に 0.1µF ＋ 10µF | |

- LDO の損失は (5 − 3.3)V × 数十 mA で 0.1W 以下
- USB だけで動かすとき、EXT_5V は VBUS から DevKitC のダイオード（D3、BAT760）を通った約 4.7V になる。LDO の余裕は 1.4V あるので、アナログ部はそのまま動く

### 4.4 電源のオン・オフ

devkitc-tad と同じ考え方（`single_board_plan.md` 7.7）。電源ボタン SW1 → D1 → 5V_EN（TPS61023 の EN）、GPIO15（PWR_EN）→ D2 → 5V_EN、R7 でプルダウン。D1 ／ D2 は B5819W。電池の逆接続保護は Q1（AO3401A）。

- オフ中は TPS61023 が入出力を切り離すので、5V が 0V になり、DevKitC もアナログ部も止まる
- USB をつないでいる間は、電源ボタンでは切れない。書き込むときは電池を抜く
- 昇圧の出力（5.06V）は VBUS からダイオードを通った電圧（約 4.7V）より高いので、両方つないだときは昇圧が供給する。D3 があるので VBUS へは逆流しない（壊れる構成ではないと考えているが、要確認）

## 5. GPIO、ボタン、LED、Grove

| GPIO | 用途 | 備考 |
|---|---|---|
| 26 ／ 25 ／ 27 | I2S の BCK ／ WS ／ DIN | DAC に直結（devkitc-tad にあった 33Ω は外した） |
| 15 | 電源ラッチ（High で TPS61023 をオンに保つ） | 4.4 |
| 34 | 電源ボタンの検出（PWR_BTN） | SW1 の側（電池の電圧、最大 3.2V）を R9 ／ R10（22k ／ 100k）で分圧。ADC で読む |
| 35 | 電池電圧（BAT_SENSE） | R11 ／ R12 で 1/2 に分圧、C15 で平滑。ADC1 |
| 13 | BT ボタン（SW2） | Low で押下。内部プルアップ |
| 14 | 赤 LED（D3、NCD0805R1、C84256） | High で点灯。220Ω（C22962）で GND へ |
| 4 | 黄 LED（D4、KT-0805Y、C2296） | 同上 |
| 22 ／ 21 | Grove I2C の SCL ／ SDA | J5（`MyLibrary:Grove I2C`）。R16 ／ R17 4.7k（C23162）で 3.3V にプルアップ（モジュール側にあれば付けない） |
| 32 ／ 33 | Grove AD の AD0 ／ AD1 | J6（`MyLibrary:Grove AD`）。ADC1 なので Bluetooth 中も使える。デジタルにも使える。devkitc-pcm と devkitc-pcm-lm だけ（devkitc-pcm-max にはない） |

- Grove の VCC は DevKitC の 3V3（J2-1）、GND は共通
- devkitc-pcm-max の回路図のテキストには「AD on IO32 / IO33」が残っているが、J6 はない
- オーディオ部が使う GPIO（DAC のミュート、アンプのシャットダウンなど）は基板ごとの文書に書く。PCM5100A 版は GPIO18（XSMT）と GPIO23（アンプのシャットダウン）

## 6. ファームウェア

`firmware-devkitc/`。

| 項目 | 内容 |
|---|---|
| 電池 | 単 3 × 2 本のしきい値（`CONFIG_BTR_BAT_LOW_MV` 2400、`CONFIG_BTR_BAT_OFF_MV` 2100） |
| 電源ボタン | GPIO34 を ADC で読む |
| LED | 赤と黄の点滅で状態を示す |

## 7. 未決定・未確認

- [ ] FB の抵抗の値と、Basic にあるか（4.3）。750k、220pF の LCSC 番号は未設定
- [ ] DevKitC のピン列の間隔（25.4mm、`single_board_plan.md` と同じく未確認）
- [ ] 5V のときの電池の持ちと、アルカリ電池での電圧降下の実測
- [ ] USB と電池を同時につないだときの動き

## A1. 利用者が買うもの（共通部分）

[115673]ESP32-DevKitC-32E ESP32-WROOM-32E開発ボード 4MB
https://akizukidenshi.com/catalog/g/g115673/
[105779]分割ロングピンソケット 1×42 (42P)
https://akizukidenshi.com/catalog/g/g105779/
[112802]PHコネクター ベース付ポスト トップ型 2P B2B-PH-K-S
https://akizukidenshi.com/catalog/g/g112802/
[112665]電池ボックス 単3×2本 PHコネクター付
https://akizukidenshi.com/catalog/g/g112665/
