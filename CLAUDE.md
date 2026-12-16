# esp-bt-audio — Claude context

Bluetooth headphone receiver: ESP32-WROOM-32E (A2DP sink) → PT8211 → LM4881, one LiPo
via a TP4056 module. Two KiCad boards (`main/`, `i2s/`), ESP-IDF firmware (`firmware/`).
See README.md for layout and `docs/esp_bt_audio_receiver.md` for the design.

## Rules

- Docs under `docs/` are in Japanese. Keep them in sync with the schematics and the
  firmware (pins, part values, behaviour) when either changes.
- Firmware builds only through `make build` in `firmware/` (Docker, `espressif/idf:v5.4.1`).
  Host Python only through `uv run`. `sdkconfig.defaults` holds deltas; `make build`
  regenerates `sdkconfig` when it or `main/Kconfig.projbuild` is newer.
- Pins in `firmware/main/Kconfig.projbuild` must match `main/esp-bt-audio.kicad_sch`.
- Don't edit `.kicad_sch` / `.kicad_pcb` by hand unless asked; the user edits in KiCad.
- The root `.gitignore` drops `*.csv` (KiCad exports); `firmware/.gitignore` re-includes
  `partitions.csv`.

## Checking the boards

`kicad-cli` is at `C:\Program Files\KiCad\10.0\bin\kicad-cli.exe` (not on PATH).

```sh
K="/c/Program Files/KiCad/10.0/bin/kicad-cli.exe"
"$K" sch erc --severity-all -o erc.rpt main/esp-bt-audio.kicad_sch
"$K" pcb drc --refill-zones --schematic-parity --severity-all -o drc.rpt main/esp-bt-audio.kicad_pcb
"$K" sch export netlist -o net.net main/esp-bt-audio.kicad_sch
```

- `--schematic-parity` needs the `.kicad_sch` next to the board; run it in place, not on
  a copy. `--refill-zones` does not save the board.
- Write reports and netlists to the scratchpad, not into the repo.
- `MyLibrary:*` symbols/footprints live in the global library `../KiCad/MyLibrary.*`.
  Pin numbering of a symbol must match its footprint (the WS2812C-2020 symbol on a
  5050 footprint was wrong once).
- Before a JLCPCB PCBA order run `bash .claude/skills/lcsc-check/check.sh` (LCSC package
  vs footprint; caught C2128 SOD-323 on a SOD-123 footprint once). It reads the LCSC field
  from the schematic, so sync it from the PCB first.
- `.claude/skills/kicad` (kicad-happy) has deeper analyzers; ask before running them,
  they are external code.

## Hardware notes

- TP4056 module (`GENERIC_TP4056_Module_wo_bat`): IN− and OUT− are the same node on the
  module and both go to GND. BAT_N must not go to GND (that bypasses the protection FETs).
- Power latch: SW5 → D3 → 3V3_EN (RT9080 EN, 100k pull-down on i2s-power); GPIO15 → D1
  holds it. GPIO34 reads SW5 through 22k/100k. Firmware drives GPIO15 high first thing
  in `app_main`, and power actually drops only when SW5 is released.
- All loads except the battery divider run from the RT9080 3.3 V output, so the board
  draws ~µA when off. WS2812B-V6 is rated 3.3–5.3 V.
- LM4881 SHUTDOWN is active high, pulled up to 3.3 V on i2s-power (amp off by default).
- ESP32 EN has 10k + 1µF on the main board; the module has no internal pull-up.
- Strapping: keep GPIO12 low/unconnected. GPIO15 is used for the power latch on purpose.

## Firmware notes

- Adapted from `../rp-esp-wifi-bta` (`components/at_btaudio`, ESP-AT based) without the
  AT layer, Wi-Fi switching and metadata.
- Bluedroid callbacks run in the BTC task; the A2DP data callback (`audio_feed`) must not
  block. I2S rate changes are applied in `audio_task`, not in the callback.
- PT8211 is LSB-justified 16 bit; with 16-bit slots that equals MSB mode
  (`I2S_STD_MSB_SLOT_DEFAULT_CONFIG`).
  It takes the right channel in the first slot (WS low), so `process()` in `audio.c`
  writes R first (verified on hardware). `slot_cfg.ws_pol` has no effect on the ESP32.
- BR/EDR TX power is capped at -6 dBm in `bt_init` on the v0.2.0 build only (slightly
  less buzz there); v0.3.0 uses the default TX power.
  remove once the hardware fix (v0.3.0) works.
- Flash via the Downloader with the board off (the Downloader's 3V3 feeds the rail).

## Hardware status

The v0.2.0 boards (JLCPCB Economic PCBA, ordered 2026-11-04) are in use. The PT8211 is
hand soldered (it once had a solder ball under pins 1-3, then was rotated; both fixed). Since then BT pairing,
LED blue states, music from an iPhone and L/R order work (test with `CONFIG_BTR_TEST_TONE`:
L 1 kHz, R 500 Hz). Open issue: a ~100 Hz buzz while Bluetooth runs, plus
distortion at low iPhone volume (PT8211). A controlled test (2026-11-14) showed the buzz
enters through the LM4881 stage: a UDA1334A module on the same 3V3/I2S was clean into
earphones directly and buzzed through the LM4881. v0.3.0 replaces both chips with a
TAD5142 (pin-controlled DAC + pseudo-differential headphone driver: 32-bit slots only, no
EN pin, jack sleeve = OUT1M at 1.65 V, not GND). Firmware selects the board with
`CONFIG_BTR_BOARD_V030` (default) / `CONFIG_BTR_BOARD_V020`. On 2026-11-30 a v0.3.0
board played music with no buzz, powered from the Downloader, the LiPo or USB. That board
has no LP5907 (U5) and JP1 closed, so VDDA comes from the shared 3V3 (RT9080); the rest
of `docs/v0.3.0_plan.md` 5.5 is still open.
v0.3.0 i2s-power also drops the TP4056 module for an MCP73831 charger with a P-MOS power
path (USB-C, header VDD = VSYS: 4.6–4.9 V on USB). Main board R9 becomes 56k, so GPIO34
(power button) must be read with the ADC (~1.5 V threshold), and GPIO35 reads VSYS, not
the cell, on USB. The hardware notes above describe v0.2.0.
On 2026-12-17 a devkitc-pcm-max board (PCM5100A + HT97220, amp side of JP1/JP2) with an
ESP32-DevKitC and `firmware-devkitc` played music from USB or the battery with no audible
noise; sound quality is below the TAD5142 but good enough (see `docs/devkitc_pcm5100_plan.md` 10.4).
See `docs/v0.2.0_conclusion.md` and `docs/v0.3.0_plan.md`. The v0.1.0 bare
PCBs (hand assembly) are untested; their GPIOs are the same, only the i2s-power header
pin order differs. Open questions: WS2812B-V6 colour order, battery ADC accuracy, LM4881
pop on amp enable.
