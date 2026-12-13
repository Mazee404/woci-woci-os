#include "touch.h"

#include <string.h>
#include "board.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "input.h"

static const char *TAG = "touch";
#define AXS5106L_ADDR 0x63
#define AXS5106L_DATA_REG 0x01
#define PACKET_LEN 14

static i2c_master_dev_handle_t s_dev;
static lv_indev_t *s_indev;
static touch_state_t s_state;

static volatile bool s_irq_flag;
static bool s_pressed;
static bool s_swiped;
static bool s_logged_down;
static int s_samples;
static uint16_t s_start_x, s_start_y;
static uint32_t s_last_poll_ms;

static esp_err_t reg_read(uint8_t reg, uint8_t *buf, size_t len)
{
    if (!s_dev) return ESP_ERR_INVALID_STATE;
    return i2c_master_transmit_receive(s_dev, &reg, 1, buf, len, pdMS_TO_TICKS(60));
}

static void IRAM_ATTR touch_isr(void *arg)
{
    (void)arg;
    s_irq_flag = true;
}

/* The controller can report the native landscape axes on some units. */
static void map_point(uint16_t raw_x, uint16_t raw_y, uint16_t *x, uint16_t *y)
{
    uint16_t mx = raw_x;
    uint16_t my = raw_y;

    if (mx >= WOCI_LCD_H_RES && mx < WOCI_LCD_V_RES && my < WOCI_LCD_H_RES) {
        uint16_t tmp = mx;
        mx = my;
        my = tmp;
    }
    if (mx >= WOCI_LCD_H_RES) mx = WOCI_LCD_H_RES - 1;
    if (my >= WOCI_LCD_V_RES) my = WOCI_LCD_V_RES - 1;

    *x = mx;
    *y = my;
}

static void touch_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;

    bool irq = s_irq_flag || gpio_get_level(WOCI_PIN_TOUCH_INT) == 0;

    /* Fallback poll in case the controller does not pulse its IRQ line. */
    uint32_t now = lv_tick_get();
    if (!irq && (uint32_t)(now - s_last_poll_ms) >= 50) {
        irq = true;
    }
    s_last_poll_ms = now;

    if (irq) {
        s_irq_flag = false;

        uint8_t pkt[PACKET_LEN] = { 0 };
        esp_err_t err = reg_read(AXS5106L_DATA_REG, pkt, sizeof(pkt));
        if (err == ESP_OK && pkt[1] > 0) {
            uint16_t raw_x = (uint16_t)(((pkt[2] & 0x0F) << 8) | pkt[3]);
            uint16_t raw_y = (uint16_t)(((pkt[4] & 0x0F) << 8) | pkt[5]);
            uint16_t x, y;
            map_point(raw_x, raw_y, &x, &y);

            if (!s_pressed) {
                s_pressed = true;
                s_swiped = false;
                s_logged_down = false;
                s_samples = 0;
                s_start_x = x;
                s_start_y = y;
            }
            s_samples++;

            if (!s_logged_down) {
                s_logged_down = true;
                ESP_LOGI(TAG, "down raw=%u,%u -> %u,%u n=%u", raw_x, raw_y, x, y, pkt[1]);
            }

            s_state.pressed = true;
            s_state.x = x;
            s_state.y = y;

            int dx = (int)x - (int)s_start_x;
            int dy = (int)y - (int)s_start_y;
            if (!s_swiped && s_samples >= 3 && dx < -60 && (dy < 0 ? -dy : dy) < 55) {
                s_swiped = true;
                ESP_LOGI(TAG, "swipe back dx=%d dy=%d", dx, dy);
                input_post_back();
            }

            data->point.x = (lv_coord_t)x;
            data->point.y = (lv_coord_t)y;
            data->state = s_swiped ? LV_INDEV_STATE_RELEASED : LV_INDEV_STATE_PRESSED;
            return;
        }
    }

    s_pressed = false;
    s_irq_flag = false;
    s_state.pressed = false;
    data->point.x = (lv_coord_t)s_state.x;
    data->point.y = (lv_coord_t)s_state.y;
    data->state = LV_INDEV_STATE_RELEASED;
}

esp_err_t touch_init(void)
{
    i2c_device_config_t dev = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = AXS5106L_ADDR,
        .scl_speed_hz = 400000,
    };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(board_i2c_bus(), &dev, &s_dev), TAG, "add touch");

    uint8_t id[3] = {0};
    if (reg_read(0x08, id, sizeof(id)) == ESP_OK) {
        ESP_LOGI(TAG, "AXS5106L id %02X %02X %02X", id[0], id[1], id[2]);
    } else {
        ESP_LOGW(TAG, "AXS5106L id read failed");
    }

    gpio_config_t io = {
        .pin_bit_mask = (1ULL << WOCI_PIN_TOUCH_INT),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    gpio_config(&io);

    if (gpio_install_isr_service(0) != ESP_OK) {
        /* Already installed by another driver: keep going. */
    }
    gpio_isr_handler_add(WOCI_PIN_TOUCH_INT, touch_isr, NULL);

    s_indev = lv_indev_create();
    if (!s_indev) return ESP_ERR_NO_MEM;
    lv_indev_set_type(s_indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(s_indev, touch_read_cb);

    ESP_LOGI(TAG, "touch ready (AXS5106L, IRQ GPIO%d, idle level %d)",
             WOCI_PIN_TOUCH_INT, gpio_get_level(WOCI_PIN_TOUCH_INT));
    return ESP_OK;
}

void touch_get(touch_state_t *out)
{
    if (!out) return;
    *out = s_state;
}

lv_indev_t *touch_indev(void)
{
    return s_indev;
}

void touch_flush(void)
{
    s_pressed = false;
    s_swiped = false;
    s_irq_flag = false;
    s_state.pressed = false;
    if (s_indev) lv_indev_reset(s_indev, NULL);
}
