/*
 * Decoded A2DP PCM -> I2S -> PCM5100A -> headphone amp, and the mute/amp control.
 *
 * The A2DP sink data callback pushes PCM into a byte ring buffer without
 * blocking; audio_task applies the AVRCP volume and writes to I2S. The DMA
 * sends zeros (digital silence) whenever the buffer runs dry.
 *
 * PCM5100A (devkitc-pcm-max / -lm): FMT = GND (Philips I2S), SCK = GND (3-wire:
 * the PLL runs from BCK, which must be 32 or 64 fs). 32-bit slots, so BCK = 64 fs,
 * left first. The volume is applied at 32 bits, so a low phone volume keeps the
 * full 16-bit resolution of the stream. No MCLK.
 *
 * The clocks run all the time: the PCM5100A powers itself down when BCK/LRCK stop
 * for more than a second, and it must have clocks before XSMT goes high.
 *
 * "Amp on" = amp enabled, then XSMT high (the DAC ramps its soft mute out).
 * "Amp off" = XSMT low, wait for the ramp, then amp shutdown. It turns on when a
 * stream starts and off CONFIG_BTR_AMP_OFF_DELAY_MS after it stops, so short
 * pauses don't click. Only audio_task touches the I2S channel and the two pins;
 * other tasks ask it through flags.
 */
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/ringbuf.h"
#include "driver/i2s_std.h"
#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "sdkconfig.h"
#include "app.h"

#define RINGBUF_SIZE  16384   /* ~90 ms at 44.1 kHz stereo */
#define CHUNK_MAX     2048    /* bytes of 16-bit input per write */

/* MAX97220A / HT97220 ~SHDN: high = on. LM4880 SHUTDOWN: low = on. */
#if CONFIG_BTR_AMP_MAX97220
#define AMP_ON_LEVEL  1
#define AMP_START_MS  10      /* MAX97220A turn-on time 5.5 ms */
#else
#define AMP_ON_LEVEL  0
#define AMP_START_MS  10
#endif
/* PCM5100A soft mute ramp: 104 samples; the datasheet wants XSMT low >= 150
 * sample periods + 0.2 ms before the supply goes. 10 ms covers 8 kHz too. */
#define MUTE_RAMP_MS  10

static const char *TAG = "audio";

static i2s_chan_handle_t s_tx;
static RingbufHandle_t s_rb;
static volatile uint32_t s_pending_rate;
static volatile uint32_t s_gain_q16 = 1 << 16;
static volatile bool s_streaming;
static volatile int64_t s_stop_us;    /* when the stream stopped, 0 = amp should stay as is */
static volatile bool s_shutdown;      /* audio_amp_off() called: amp stays off for good */
static volatile bool s_amp_on;
static uint32_t s_dropped;
static volatile uint32_t s_underruns; /* DMA buffers sent as zeros because no data was queued */
static bool s_tone;          /* test tone owns the output; Bluetooth data is ignored */

static void amp_set(bool on)
{
    if (on == s_amp_on) {
        return;
    }
    if (on) {
        gpio_set_level(CONFIG_BTR_AMP_SD_GPIO, AMP_ON_LEVEL);
        vTaskDelay(pdMS_TO_TICKS(AMP_START_MS));
        gpio_set_level(CONFIG_BTR_DAC_XSMT_GPIO, 1);
    } else {
        gpio_set_level(CONFIG_BTR_DAC_XSMT_GPIO, 0);
        vTaskDelay(pdMS_TO_TICKS(MUTE_RAMP_MS));
        gpio_set_level(CONFIG_BTR_AMP_SD_GPIO, !AMP_ON_LEVEL);
    }
    s_amp_on = on;
    ESP_LOGI(TAG, "amp %s", on ? "on" : "off");
}

static void drain_ringbuf(void)
{
    size_t n;
    void *p;
    while ((p = xRingbufferReceiveUpTo(s_rb, &n, 0, RINGBUF_SIZE)) != NULL) {
        vRingbufferReturnItem(s_rb, p);
    }
}

/* in: interleaved L/R int16. out: int32 per slot, L first (unless swapped).
 * gain is Q16 (65536 = unity): l * g is the 16-bit sample in the upper half of
 * the 32-bit word, scaled without losing the low bits. -32768 * 65536 = INT32_MIN,
 * 32767 * 65536 < INT32_MAX: no overflow. */
static void process(const int16_t *in, int32_t *out, size_t samples)
{
    int32_t g = (int32_t)s_gain_q16;
    for (size_t i = 0; i < samples; i += 2) {
#if CONFIG_BTR_SWAP_LR
        out[i] = in[i + 1] * g;
        out[i + 1] = in[i] * g;
#else
        out[i] = in[i] * g;
        out[i + 1] = in[i + 1] * g;
#endif
    }
}

static void apply_rate(uint32_t hz)
{
    i2s_std_clk_config_t clk = I2S_STD_CLK_DEFAULT_CONFIG(hz);
    /* The clock can only change while the channel is stopped. Mute first so the
     * PCM5100A doesn't click while its PLL relocks. */
    if (s_amp_on) {
        gpio_set_level(CONFIG_BTR_DAC_XSMT_GPIO, 0);
        vTaskDelay(pdMS_TO_TICKS(MUTE_RAMP_MS));
    }
    i2s_channel_disable(s_tx);
    if (i2s_channel_reconfig_std_clock(s_tx, &clk) != ESP_OK) {
        ESP_LOGE(TAG, "rate %lu Hz failed", (unsigned long)hz);
    }
    i2s_channel_enable(s_tx);
    if (s_amp_on) {
        vTaskDelay(pdMS_TO_TICKS(MUTE_RAMP_MS));
        gpio_set_level(CONFIG_BTR_DAC_XSMT_GPIO, 1);
    }
    ESP_LOGI(TAG, "I2S %lu Hz", (unsigned long)hz);
}

/* Every 10 s while streaming: what reached I2S, to tell data problems from
 * analog ones. */
static uint32_t s_stat_bytes, s_stat_fed;
static int s_stat_peak;
static int64_t s_stat_t;

static void stats(const int16_t *s, size_t samples)
{
    for (size_t i = 0; i < samples; i++) {
        int v = s[i] < 0 ? -s[i] : s[i];
        if (v > s_stat_peak) {
            s_stat_peak = v;
        }
    }
    s_stat_bytes += samples * 4;
    int64_t now = esp_timer_get_time();
    if (now - s_stat_t >= 10000000) {
        ESP_LOGI(TAG, "10 s: in %lu B, out %lu B, dropped %lu, underruns %lu, peak %d, gain %lu/65536, first %04x %04x",
                 (unsigned long)s_stat_fed, (unsigned long)s_stat_bytes, (unsigned long)s_dropped,
                 (unsigned long)s_underruns, s_stat_peak, (unsigned long)s_gain_q16, (uint16_t)s[0], (uint16_t)s[1]);
        s_underruns = 0;
        s_stat_t = now;
        s_stat_bytes = s_stat_fed = 0;
        s_stat_peak = 0;
    }
}

/* TX "send queue overflow": the DMA reached a buffer nobody refilled. */
static IRAM_ATTR bool on_underrun(i2s_chan_handle_t handle, i2s_event_data_t *event, void *ctx)
{
    s_underruns++;
    return false;
}

static void audio_task(void *arg)
{
    static int16_t in[CHUNK_MAX / 2];
    static int32_t out[CHUNK_MAX / 2];
    for (;;) {
        uint32_t rate = s_pending_rate;
        if (rate) {
            s_pending_rate = 0;
            apply_rate(rate);
        }

        if (s_shutdown) {
            amp_set(false);
            drain_ringbuf();
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        if (s_streaming) {
            amp_set(true);
        } else if (s_stop_us && esp_timer_get_time() - s_stop_us >= (int64_t)CONFIG_BTR_AMP_OFF_DELAY_MS * 1000) {
            s_stop_us = 0;
            amp_set(false);
        }

        size_t n = 0;
        uint8_t *p = xRingbufferReceiveUpTo(s_rb, &n, pdMS_TO_TICKS(50), CHUNK_MAX);
        if (!p) {
            continue;
        }
        /* Writes are whole stereo frames and the buffer size is a multiple of 4;
         * mask anyway so L/R never desync. */
        size_t len = n & ~(size_t)3;
        memcpy(in, p, len);
        vRingbufferReturnItem(s_rb, p);
        /* Data can only be left over from a stream that just stopped. */
        if (len == 0 || !s_amp_on) {
            continue;
        }
        size_t samples = len / 2;
        process(in, out, samples);
        stats(in, samples);
        size_t written;
        i2s_channel_write(s_tx, out, samples * sizeof(int32_t), &written, portMAX_DELAY);
    }
}

esp_err_t audio_init(void)
{
    /* DAC muted and amp off until the first stream (the pull resistors on the
     * board hold the same levels before this runs). */
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << CONFIG_BTR_DAC_XSMT_GPIO) | (1ULL << CONFIG_BTR_AMP_SD_GPIO),
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_set_level(CONFIG_BTR_DAC_XSMT_GPIO, 0);
    gpio_set_level(CONFIG_BTR_AMP_SD_GPIO, !AMP_ON_LEVEL);
    ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "mute/amp gpio");

    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan.auto_clear = true;   /* send zeros on underrun instead of repeating old data */
    ESP_RETURN_ON_ERROR(i2s_new_channel(&chan, &s_tx, NULL), TAG, "i2s channel");
    i2s_std_config_t std = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(44100),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = CONFIG_BTR_I2S_BCK_GPIO,
            .ws = CONFIG_BTR_I2S_WS_GPIO,
            .dout = CONFIG_BTR_I2S_DATA_GPIO,
            .din = I2S_GPIO_UNUSED,
        },
    };
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(s_tx, &std), TAG, "i2s std");
    i2s_event_callbacks_t cbs = { .on_send_q_ovf = on_underrun };
    ESP_RETURN_ON_ERROR(i2s_channel_register_event_callback(s_tx, &cbs, NULL), TAG, "i2s cb");
    /* Always clocked; XSMT and the amp shutdown pin are the on/off switch. */
    ESP_RETURN_ON_ERROR(i2s_channel_enable(s_tx), TAG, "i2s enable");

    s_rb = xRingbufferCreate(RINGBUF_SIZE, RINGBUF_TYPE_BYTEBUF);
    if (!s_rb) {
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreate(audio_task, "audio", 3072, NULL, configMAX_PRIORITIES - 3, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void audio_set_rate(uint32_t hz)
{
    s_pending_rate = hz;
}

void audio_set_volume(uint8_t vol)
{
    if (vol > 127) {
        vol = 127;
    }
    /* Square law: a rough perceptual taper, 127 -> unity (65536). */
    s_gain_q16 = ((uint32_t)vol * vol * (1u << 16)) / (127 * 127);
}

void audio_stream_event(bool started)
{
    if (s_tone) {
        return;
    }
    s_streaming = started;
    if (started) {
        s_stop_us = 0;
        /* Count only what happens during playback; idle DMA sends zeros on purpose. */
        s_underruns = 0;
        s_stat_t = esp_timer_get_time();
    } else {
        s_stop_us = esp_timer_get_time();
        drain_ringbuf();
    }
}

void audio_feed(const uint8_t *buf, uint32_t len)
{
    if (s_tone || !s_streaming || s_shutdown) {
        return;
    }
    s_stat_fed += len;
    if (xRingbufferSend(s_rb, buf, len & ~3u, 0) != pdTRUE) {
        s_dropped += len;
    }
}

#if CONFIG_BTR_TEST_TONE
#include <math.h>

static void tone_task(void *arg)
{
    /* 441 frames = 10 ms at 44.1 kHz: whole cycles of 1 kHz and 500 Hz. */
    static int16_t buf[441 * 2];
    for (int i = 0; i < 441; i++) {
        buf[2 * i]     = (int16_t)(8192 * sinf(2 * (float)M_PI * 1000 * i / 44100));
        buf[2 * i + 1] = (int16_t)(8192 * sinf(2 * (float)M_PI * 500 * i / 44100));
    }
    while (!s_shutdown) {
        xRingbufferSend(s_rb, buf, sizeof(buf), pdMS_TO_TICKS(100));
    }
    vTaskDelete(NULL);
}

void audio_test_tone(void)
{
    ESP_LOGW(TAG, "test tone: L 1 kHz, R 500 Hz, -12 dBFS");
    s_gain_q16 = 1 << 16;
    audio_stream_event(true);
    s_tone = true;
    xTaskCreate(tone_task, "tone", 2048, NULL, 5, NULL);
}
#endif

void audio_amp_off(void)
{
    /* audio_task owns the pins and the I2S channel: ask it and wait (it polls
     * every 50 ms, or finishes the DMA write in progress, then mutes). */
    s_streaming = false;
    s_stop_us = 0;
    s_shutdown = true;
    for (int i = 0; i < 20 && s_amp_on; i++) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (s_amp_on) {
        ESP_LOGW(TAG, "amp did not turn off");
    }
}
