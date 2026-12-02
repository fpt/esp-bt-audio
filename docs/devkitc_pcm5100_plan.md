# devkitc-pcm5100 の検討

devkitc-pt（PT8211 ＋ LM4881）の DAC を PCM5100A に替えた版のベースボードの検討（2026-12-02）。
ESP32-DevKitC、電池、昇圧 5V、ボタン、LED、Grove は devkitc-pt と同じ（`devkitc_pt8211_plan.md`）。
回路図は `devkitc-pcm/devkitc-pcm.kicad_sch`（devkitc-pt の回路図を元にした）。

参照した資料:

- PCM510xA データシート（TI SLAS859C）。ピン配置は 7 章、3 線式 I2S と PLL は 9.3.5.3 と表 11、標準回路は 10.1 の図 33、電源の投入と切断は 11 章

## 1. なぜ作るか

| 項目 | 内容 |
|---|---|
| きっかけ | PCM5100APWR（C131154）が JLCPCB の Economic PCBA で載せられる |
| PT8211 との違い | 32 ビットの入力を受け、出力は GND 中心の 2.1Vrms。小さな音でも歪みにくい（v0.2.0 の PT8211 は音量を下げると歪んだ） |
| 音量 | 32 ビットのまま Bluetooth（AVRCP）の音量で下げる。TAD5142 版と同じ考え方なので、2 連ポットはやめた |
| 位置づけ | TAD5142 が届くまでの代わり。devkitc-pt より部品の手はんだが少ない |

## 2. 構成

```
GPIO26/25/27 (BCK/WS/DIN) --> PCM5100A (U2) --> 470Ω + 2.2nF --> LINE_L / LINE_R
                                                                   |            |
                                                      1µF -> LM4881 (x0.21) -> 470µF -> AMP_L / AMP_R
                                                                   |            |
                                                       JP1 / JP2 (3 パッドのはんだジャンパ) --> ジャック
```

- JP1 ／ JP2 は 1-2 がつながった状態で出荷される（Bridged12）。1-2 ＝ LM4881 の出力をジャックへ。
- 1-2 を切って 2-3 をつなぐと、LINE（PCM5100A の出力をフィルタに通しただけのもの）がジャックに出る。このときは LM4881（U5）と出力コンデンサ（C21 ／ C22）を載せなくてよい。

## 3. devkitc-pt からの変更

| 項目 | devkitc-pt | devkitc-pcm |
|---|---|---|
| DAC | PT8211（SOP-8、手はんだ） | PCM5100A（TSSOP-20、C131154、JLCPCB で実装） |
| DAC の出力 | 1µF で直流を切ってポットへ | GND 中心なのでコンデンサなし。470Ω ＋ 2.2nF のフィルタ（データシート図 33） |
| 音量 | RV1（RK12L 2 連 10kA） | なし。Bluetooth の音量（デジタル、32 ビット） |
| LM4881 のゲイン | 20k ／ 20k（x1） | Rf 4.7k ／ Ri 22k（x0.21、-13.4dB） |
| 出力の切り替え | なし | JP1 ／ JP2（アンプ ／ ライン） |
| GPIO18 | 未使用 | XSMT（PCM5100A のソフトミュート） |
| DevKitC の 3V3（J2-1） | Grove の VCC | Grove の VCC と PCM5100A の DVDD |
| VDDA の LDO | NJM2884U1-33（SOT-89-5、手はんだ） | LP5907MFX-3.3（U4、SOT-23-5、JLCPCB で実装）。EN は IN につなぐ。入力 1µF（C23）、出力 10µF（C14）はそのまま |

## 4. PCM5100A（U2）のつなぎ方

| ピン | 接続 | 理由 |
|---|---|---|
| CPVDD（1）、AVDD（8） | VDDA（3.3V、LP5907） | アナログ側。0.1µF ＋ 10µF ずつ（C28 ／ C29、C30 ／ C31） |
| DVDD（20） | +3V3（DevKitC の 3V3） | デジタル側。I/O も 3.3V になる。0.1µF ＋ 10µF（C1 ／ C2） |
| LDOO（18） | 0.1µF ＋ 10µF（C25 ／ C26） | 内部 LDO（1.8V）の出力。外から電源は入れない |
| CAPP（2）／ CAPM（4） | 2.2µF（C24） | チャージポンプのフライングコンデンサ |
| VNEG（5） | 2.2µF（C27）で GND へ | -3.3V のレール |
| CPGND（3）、DGND（19）、AGND（9） | GND | ベタ GND に直接 |
| SCK（12） | GND | 3 線式 I2S。BCK から PLL でクロックを作る |
| BCK（13）／ LRCK（15）／ DIN（14） | GPIO26 ／ 25 ／ 27 | devkitc-pt と同じ |
| FMT（16） | GND | I2S 形式 |
| FLT（11） | GND | 通常の遅延のフィルタ |
| DEMP（10） | GND | ディエンファシスなし |
| XSMT（17） | GPIO18、R20 100k で GND へ | 電源投入時はミュート。ファームウェアが I2S を始めてから High にする |
| OUTL（6）／ OUTR（7） | 470Ω（R18 ／ R19）＋ 2.2nF（C32 ／ C33） | データシート図 33 の出力フィルタ。負荷は 1kΩ 以上 |

- PLL が動く BCK は 32fs と 64fs（表 11）。ESP32 の 32 ビットスロットのステレオなら 64fs。
- BCK と LRCK が 1 秒以上止まると、PCM5100A は自動でパワーダウンする（11.5.2）。

## 5. レベル

| 箇所 | フルスケールのとき |
|---|---|
| LINE（PCM5100A の出力） | 2.1Vrms（約 5.9Vpp）、GND 中心 |
| LM4881 の出力（x0.21） | 約 0.45Vrms（約 1.3Vpp）。32Ω で約 6mW。3.3V 電源で余裕がある |
| 低域のカットオフ | 入力 1µF と 22k で約 7Hz、出力 470µF と 32Ω で約 11Hz |

- ゲインは低めにした。音が小さければ Rf（R8 ／ R15）を 10k（x0.45、約 0.95Vrms）まで上げられる。それより上げると 3.3V の LM4881 では歪む。
- ライン出力（JP を 2-3）では 2.1Vrms がそのまま出る。ヘッドホンを直接つながない（PCM5100A の負荷は 1kΩ 以上）。

## 6. 回路図で決めたこと

| 項目 | 内容 |
|---|---|
| U2 | PCM5100A（`Audio:PCM5100A`、`Package_SO:TSSOP-20_4.4x6.5mm_P0.65mm`、LCSC C131154） |
| JP1 ／ JP2 | `Jumper:SolderJumper_3_Bridged12`、フットプリント `Jumper:SolderJumper-3_P1.3mm_Bridged12_RoundedPad1.0x1.5mm_NumberLabels`。1 ＝ AMP、2 ＝ ジャック、3 ＝ LINE |
| R1 ／ R2 | 22k（C31850）。LM4881 の入力抵抗 |
| R8 ／ R15 | 4.7k（C23162）。LM4881 の帰還抵抗。C19 ／ C20 220pF はそのまま（約 150kHz） |
| R20 | 100k（C25803）。XSMT のプルダウン |
| RV1 | 削除。C3 ／ C4（PT8211 の後の 1µF）も削除 |
| ネット名 | PT_L ／ PT_R → DAC_L ／ DAC_R。POT_L_W ／ POT_R_W → LINE_L ／ LINE_R。C21 ／ C22 の出力は AMP_L ／ AMP_R |

LCSC 番号が未定の部品（JLCPCB のツールで Basic を選ぶ）:

- 2.2µF 0603（C24、C27）
- 470Ω 0603（R18、R19）
- 2.2nF 0603（C32、C33）
- 750k（R5、devkitc-pt と同じ）

## 7. ファームウェアでやること

- devkitc-pcm 用のボード設定を作る。I2S は標準（Philips）形式、32 ビットスロット（TAD5142 版の設定に近い）。
- I2S のクロックを出してから XSMT（GPIO18）を High にする。
- 電源を切る前に XSMT を Low にし、少し待ってから電源ラッチを放す。データシート 11 章は、電源が落ちる 150 サンプル周期 ＋ 0.2ms 以上前に XSMT を Low にするよう求めている。
- LM4881 の SHUTDOWN（GPIO23）は devkitc-pt と同じ。ライン出力にした基板では High のままにする。
- 音量は Bluetooth の音量（AVRCP）だけにする。固定にしない。

## 8. 確認すること

- [x] ファイル名を `devkitc-pcm` にそろえた
- [x] PCB を回路図から更新（F8）。RV1 を消し、U2 を TSSOP-20 にし、JP1 ／ JP2 をジャックの近くに置く
- [x] PCM5100A のまわりの配置。VNEG と CAPP ／ CAPM のコンデンサはピンのすぐそば。アナログ出力は DevKitC と昇圧から離す
- [ ] 発注前に `lcsc-check`
- [ ] ノイズ。v0.2.0 のブーンという音が LM4881 経由なら、ライン出力（JP を 2-3）で比べられる

## 9. 発注（PCBA の見積もり、2026-12-03）

- JLCPCB の PCBA の見積もりは 9841 円。部品でいちばん高いのは LM4881（U5）で 1910 円。
- U5 は JLCPCB で載せなくてもよい部品にする（BOM と配置ファイルの両方から外す）。SOIC-8 なので手はんだできる。
- U5 を載せないときの選び方:
  - 手はんだで U5 を付ける: JP1 ／ JP2 は 1-2 のまま（ヘッドホン用）。
  - U5 を付けない: JP1 ／ JP2 の 1-2 を切り、2-3 をつなぐ（ライン出力）。2.1Vrms が出るので、アンプ付きスピーカーなどにつなぐ。ヘッドホンを直接つながない（PCM5100A の負荷は 1kΩ 以上）。U5 のまわりの C5 ／ C6、C7 ／ C16 ／ C17 ／ C18、C19 ／ C20、C21 ／ C22、R1 ／ R2 ／ R3 ／ R8 ／ R15 も不要。
- 比べると: TAD5142 版（devkitc-tad）より安く、PT8211 版（devkitc-pt）より組み立てが楽（DAC と LDO を JLCPCB が載せる）。
