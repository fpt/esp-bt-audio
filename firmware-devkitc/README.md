# esp-bt-audio firmware for devkitc-pcm-max

ESP-IDF v5.4 firmware for an ESP32-DevKitC-32E plugged into the devkitc-pcm-max base
board (`../devkitc-pcm-max/`): Bluetooth A2DP sink + AVRCP, decoded audio out over I2S
to a PCM5100A, then a MAX97220A / HT97220 headphone amp. It also runs devkitc-pcm-lm
(LM4880, select it in menuconfig, "Headphone amp").
Derived from `../firmware` (main board + i2s-power v0.3.0, TAD5142); the Bluetooth code
is the same.

Hardware: [../docs/devkitc_pcm5100_plan.md](../docs/devkitc_pcm5100_plan.md)
(sections 4, 7 and 10.4), and [../docs/devkitc_pt8211_plan.md](../docs/devkitc_pt8211_plan.md)
for the battery, boost, latch, buttons and LEDs.

## Build and flash

Requires Docker and [uv](https://docs.astral.sh/uv/) on the host. Nothing else is installed.

```bash
make build                 # ESP-IDF in Docker (espressif/idf:v5.4.1), output in build/
make flash                 # through the DevKitC's own USB port (auto reset)
make monitor               # log console (UART0), 115200
make erase                 # clears NVS (pairing, volume)
make menuconfig            # pins and options: "BT Audio Receiver"
make help
```

On macOS/Linux `PORT` is auto-detected; on Windows pass `PORT=COM5`.
With USB plugged in, the ESP32 runs from USB whatever the power latch does.

## Pins

| GPIO | Net | Function |
|---|---|---|
| 26 / 25 / 27 | BCLK / WS / DIN | I2S → PCM5100A (U2) |
| 18 | XSMT | PCM5100A soft mute (low = muted, R20 100k pull-down) |
| 23 | AMP_~{SHDN} | MAX97220A / HT97220 (U5) ~SHDN, low = off (R3 100k pull-down). LM4880: high = off |
| 15 | PWR_EN | Power latch: D2 → TPS61023 EN (high keeps the 5 V boost on) |
| 34 | PWR_BTN | Power button SW1 (VBAT through R9 22k / R10 100k, read with the ADC, pressed ≥ 1.5 V) |
| 13 | BTN_BT | BT button SW2 (low = pressed, internal pull-up) |
| 14 | LED_RED | Red LED D3 (high = on) |
| 4 | LED_YEL | Yellow LED D4 (high = on) |
| 35 | BAT_SENSE | Battery voltage (R11 / R12 100k / 100k, ADC1) |

All pins can be changed in menuconfig (`main/Kconfig.projbuild`). GPIO21 / 22 go to the
Grove I2C connector and are unused.

## Behaviour

| Control | Action |
|---|---|
| Power button, press | power on (hold until the yellow LED blinks) |
| Power button, hold 2 s | power off (red LED; power drops on release) |
| BT button, press | play / pause |
| BT button, hold 3 s | pairing mode (drops the current phone, discoverable) |

| LED | State |
|---|---|
| yellow, fast blink | pairing (discoverable) or connecting |
| yellow, short blip | waiting for the last phone |
| yellow, on with short gaps | connected |
| yellow, steady | playing |
| red, short blip | battery low (< 2.4 V by default) |
| red, steady | powering off |

- After power-on the receiver is discoverable and reconnects to the last phone, until
  the idle power-off (30 s) unless a phone connects.
- The phone's volume (AVRCP absolute volume) scales the samples at 32 bits before the
  DAC, so a low volume keeps the full 16-bit resolution.
- The I2S clocks always run (the PCM5100A needs them before unmute and powers down if
  they stop for 1 s). When audio starts: amp on, 10 ms, XSMT high. 5 s after it stops:
  XSMT low, 10 ms for the mute ramp, amp off. Sample rate changes are muted the same way.
- Automatic power-off: five consecutive battery readings below 2.1 V
  (sampled once per second), or 30 s without a connection
  (`CONFIG_BTR_IDLE_OFF_SEC`, counted from power-on and from each disconnect). Each
  power-off logs its reason.
  Power-off mutes the DAC and shuts the amp down before releasing the latch.
- The battery thresholds default to 2.4 V for the warning and 2.1 V for
  power-off with two AA cells in series. Readings below 2.0 V are treated
  as no battery connected.

## I2S format

PCM5100A, FMT = GND, SCK = GND (3-wire, PLL from BCK): Philips I2S, 32-bit slots
(BCK = 64 fs), left first, 16-bit sample × gain in the 32-bit word.

## Layout

```
main/
  main.c        boot order: power latch first, then NVS, audio, power, UI, BT
  bt.c          GAP / A2DP sink / AVRCP CT+TG (same as ../firmware)
  audio.c       ring buffer -> 32-bit volume -> I2S (PCM5100A), XSMT + amp control
  ui.c          buttons + red / yellow LEDs
  power.c       power latch, battery ADC, auto power-off, power button ADC
  Kconfig.projbuild
sdkconfig.defaults   deltas on IDF defaults (Classic BT only, 160 MHz, -O2)
partitions.csv       single 3 MB factory app
```

## Not verified on hardware yet

All of it: L/R order (`CONFIG_BTR_TEST_TONE`, `CONFIG_BTR_SWAP_LR`), pops on
mute/unmute and amp enable, 44.1 ⇔ 48 kHz switching, the power button ADC threshold,
battery reading accuracy.
