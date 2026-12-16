/*
 * Buttons and the two status LEDs (devkitc-pcm-max base board).
 *
 * Power button (SW1, GPIO34 through 22k/100k from the battery, read with the ADC,
 * high = pressed):
 *   long press (>= 2 s)  power off. The red LED turns on once the threshold is
 *                        reached; the power actually drops when the button is released.
 *   The press that powered the board on is ignored until it is released.
 *
 * BT button (SW2, GPIO13, low = pressed):
 *   short press          play / pause
 *   long press (>= 3 s)  pairing mode (drops the current phone, discoverable)
 *
 * LEDs (D4 yellow on GPIO4 = Bluetooth, D3 red on GPIO14 = power; high = on):
 *   yellow, fast blink       pairing (discoverable) or connecting
 *   yellow, short blip       waiting for the last phone
 *   yellow, on, short gaps   connected
 *   yellow, steady           connected and playing
 *   red, short blip          battery low
 *   red, steady              powering off
 *
 * One task polls both buttons every 20 ms and sets the LEDs.
 * Adapted from rp-esp-wifi-bta components/at_btaudio/src/bta_ui.c.
 */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include "sdkconfig.h"
#include "app.h"

#define TICK_MS          20
#define DEBOUNCE_TICKS   3        /* 60 ms stable level */
#define PWR_LONG_MS      2000
#define BT_LONG_MS       3000

static const char *TAG = "ui";

typedef struct {
    int gpio;
    bool active_high;
    int long_ms;
    bool pressed;
    bool long_fired;
    bool armed;          /* false until first seen released (power button at boot) */
    int stable;
    int64_t press_t;
} button_t;

enum { BTN_NONE, BTN_SHORT, BTN_LONG };

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

/* ------------------------------------------------------------------ LEDs */

static void leds_set(bool yellow, bool red)
{
    gpio_set_level(CONFIG_BTR_LED_YEL_GPIO, yellow);
    gpio_set_level(CONFIG_BTR_LED_RED_GPIO, red);
}

static bool yellow_pattern(const bt_status_t *st, int64_t t)
{
    if (st->conn == BT_CONN_CONNECTED) {
        return st->audio_started || (t % 2000) >= 100;     /* playing: steady */
    }
    if (st->conn == BT_CONN_CONNECTING || bt_is_pairing()) {
        return (t / 250) % 2;                              /* 2 Hz blink */
    }
    return (t % 2000) < 100;                               /* blip every 2 s */
}

static bool red_pattern(int64_t t)
{
    return power_battery_low() && (t % 2000) < 150;
}

/* ------------------------------------------------------------------ buttons */

static bool button_level(const button_t *b)
{
    if (b->gpio == CONFIG_BTR_PWR_BTN_GPIO) {
        return power_button_pressed();
    }
    return gpio_get_level(b->gpio) == (b->active_high ? 1 : 0);
}

static int button_poll(button_t *b, int64_t t)
{
    bool level_pressed = button_level(b);
    int ev = BTN_NONE;
    b->stable = level_pressed == b->pressed ? 0 : b->stable + 1;
    if (b->stable >= DEBOUNCE_TICKS) {
        b->stable = 0;
        b->pressed = level_pressed;
        if (b->pressed) {
            b->press_t = t;
            b->long_fired = false;
        } else if (!b->armed) {
            b->armed = true;
        } else if (!b->long_fired) {
            ev = BTN_SHORT;
        }
    }
    if (b->armed && b->pressed && !b->long_fired && t - b->press_t >= b->long_ms) {
        b->long_fired = true;
        ev = BTN_LONG;
    }
    return ev;
}

static void ui_task(void *arg)
{
    /* The power button is still held from switching on: start "pressed", unarmed. */
    button_t pwr = { .gpio = CONFIG_BTR_PWR_BTN_GPIO, .active_high = true, .long_ms = PWR_LONG_MS,
                     .pressed = true };
    button_t bt = { .gpio = CONFIG_BTR_BT_BTN_GPIO, .active_high = false, .long_ms = BT_LONG_MS,
                    .armed = true };

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(TICK_MS));
        int64_t t = now_ms();

        if (button_poll(&pwr, t) == BTN_LONG) {
            ESP_LOGI(TAG, "power button held (GPIO34 %lu mV)", (unsigned long)power_button_mv());
            leds_set(false, true);
            power_off();
        }
        switch (button_poll(&bt, t)) {
        case BTN_SHORT:
            bt_key(BT_KEY_PLAYPAUSE);
            break;
        case BTN_LONG:
            bt_set_pairing(true);
            break;
        default:
            break;
        }

        bt_tick();
        bt_status_t st;
        bt_get_status(&st);
        leds_set(yellow_pattern(&st, t), red_pattern(t));
    }
}

esp_err_t ui_init(void)
{
    /* GPIO34 (power button) is read with the ADC; power.c configures it. */
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << CONFIG_BTR_BT_BTN_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "bt button");

    io = (gpio_config_t){
        .pin_bit_mask = (1ULL << CONFIG_BTR_LED_YEL_GPIO) | (1ULL << CONFIG_BTR_LED_RED_GPIO),
        .mode = GPIO_MODE_OUTPUT,
    };
    leds_set(false, false);
    ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "leds");

    if (xTaskCreate(ui_task, "ui", 3072, NULL, 3, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
