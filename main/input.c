#include "input.h"

#include <string.h>
#include "board.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "input";

static QueueHandle_t s_q;

static void post(input_event_t ev)
{
    if (!s_q) return;
    xQueueSend(s_q, &ev, 0);
}

void input_post_back(void)
{
    input_event_t ev = { .type = INPUT_BACK, .delta = 0 };
    post(ev);
}

typedef struct {
    int gpio;
    bool level;         /* raw level */
    bool stable;        /* debounced level */
    int64_t changed_ms;
    int64_t pressed_ms;
    input_type_t on_release;
} button_t;

static button_t s_enc_btn = { .gpio = WOCI_PIN_ENC_BTN, .on_release = INPUT_CONFIRM };
static button_t s_boot_btn = { .gpio = WOCI_PIN_BOOT, .on_release = INPUT_BACK };

static void button_scan(button_t *b, int64_t now)
{
    bool raw = gpio_get_level(b->gpio) == 0; /* active low */
    if (raw != b->level) {
        b->level = raw;
        b->changed_ms = now;
    }
    if (now - b->changed_ms >= 20 && b->stable != b->level) {
        b->stable = b->level;
        if (b->stable) {
            b->pressed_ms = now;
        } else {
            int64_t held = now - b->pressed_ms;
            if (held >= 20 && held < 1200) {
                ESP_LOGI(TAG, "button gpio %d -> event %d", b->gpio, b->on_release);
                input_event_t ev = { .type = b->on_release, .delta = 0 };
                post(ev);
            }
        }
    }
}

static void input_task(void *arg)
{
    (void)arg;

    gpio_config_t io = {
        .pin_bit_mask = (1ULL << WOCI_PIN_ENC_A) | (1ULL << WOCI_PIN_ENC_B) |
                        (1ULL << WOCI_PIN_ENC_BTN) | (1ULL << WOCI_PIN_BOOT),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);

    s_enc_btn.level = s_enc_btn.stable = (gpio_get_level(s_enc_btn.gpio) == 0);
    s_boot_btn.level = s_boot_btn.stable = (gpio_get_level(s_boot_btn.gpio) == 0);
    int64_t now = esp_timer_get_time() / 1000;
    s_enc_btn.changed_ms = s_boot_btn.changed_ms = now;
    s_enc_btn.pressed_ms = s_boot_btn.pressed_ms = now;

    int last = (gpio_get_level(WOCI_PIN_ENC_A) << 1) | gpio_get_level(WOCI_PIN_ENC_B);
    int acc = 0;
    int64_t last_move = now;

    while (true) {
        now = esp_timer_get_time() / 1000;

        int cur = (gpio_get_level(WOCI_PIN_ENC_A) << 1) | gpio_get_level(WOCI_PIN_ENC_B);
        if (cur != last) {
            int tr = (last << 2) | cur;
            if (tr == 0x01 || tr == 0x07 || tr == 0x0E || tr == 0x08) {
                acc++;
                last_move = now;
            } else if (tr == 0x02 || tr == 0x0B || tr == 0x0D || tr == 0x04) {
                acc--;
                last_move = now;
            }
            last = cur;
        }

        /* One mechanical detent produces four quadrature edges: post one
           list step per detent so the menu does not fly. */
        if (now - last_move >= 10) {
            int steps = acc / 4;
            acc -= steps * 4;
            if (steps != 0) {
                input_event_t ev = { .type = INPUT_ROTATE, .delta = steps };
                post(ev);
            }
        }

        button_scan(&s_enc_btn, now);
        button_scan(&s_boot_btn, now);

        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

esp_err_t input_init(void)
{
    s_q = xQueueCreate(32, sizeof(input_event_t));
    if (!s_q) return ESP_ERR_NO_MEM;
    xTaskCreatePinnedToCore(input_task, "input", 4096, NULL, 7, NULL, 0);
    ESP_LOGI(TAG, "encoder + buttons ready");
    return ESP_OK;
}

bool input_poll(input_event_t *ev, TickType_t ticks)
{
    if (!s_q) return false;
    return xQueueReceive(s_q, ev, ticks) == pdTRUE;
}
