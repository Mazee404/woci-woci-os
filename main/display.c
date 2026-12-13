#include "display.h"

#include <string.h>
#include "board.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "display";

#define LCD_HOST SPI2_HOST
#define LCD_PCLK_HZ (80 * 1000 * 1000)
#define DRAW_LINES 40
#define DRAW_BUF_SIZE (WOCI_LCD_H_RES * DRAW_LINES * 2)

static esp_lcd_panel_io_handle_t s_io;
static lv_display_t *s_disp;
static lv_color_t *s_buf1;
static lv_color_t *s_buf2;
static esp_timer_handle_t s_tick;

typedef struct {
    uint8_t cmd;
    uint8_t data[16];
    uint8_t len;
    uint16_t delay_ms;
} lcd_cmd_t;

static const lcd_cmd_t s_init_cmds[] = {
    {0xFE, {0}, 0, 0}, {0xEF, {0}, 0, 0}, {0x80, {0xC0}, 1, 0}, {0x81, {0x01}, 1, 0},
    {0x82, {0x07}, 1, 0}, {0x83, {0x38}, 1, 0}, {0x88, {0x64}, 1, 0}, {0x89, {0x86}, 1, 0},
    {0x8B, {0x3C}, 1, 0}, {0x8D, {0x51}, 1, 0}, {0x8E, {0x70}, 1, 0}, {0x35, {0x00}, 1, 0},
    {0x36, {0x48}, 1, 0}, {0x3A, {0x05}, 1, 0}, {0xBF, {0x1F}, 1, 0}, {0x7D, {0x45, 0x06}, 2, 0},
    {0xEE, {0x00, 0x06}, 2, 0}, {0xF4, {0x53}, 1, 0}, {0xF6, {0x17, 0x08}, 2, 0}, {0x70, {0x4F, 0x4F}, 2, 0},
    {0x71, {0x12, 0x20}, 2, 0}, {0x72, {0x12, 0x20}, 2, 0}, {0xB5, {0x50}, 1, 0}, {0xBA, {0x00}, 1, 0},
    {0xEC, {0x71}, 1, 0}, {0x7B, {0x00, 0x0D}, 2, 0}, {0x7C, {0x0D, 0x03}, 2, 0}, {0xF5, {0x02, 0x10, 0x12}, 3, 0},
    {0xF0, {0x0C, 0x11, 0x0B, 0x0A, 0x05, 0x32, 0x44, 0x8E, 0x9A, 0x29, 0x2E, 0x5F}, 12, 0},
    {0xF1, {0x0B, 0x11, 0x0B, 0x07, 0x07, 0x32, 0x45, 0xBD, 0x8D, 0x21, 0x28, 0xAF}, 12, 0},
    {0x2A, {0x00, 0x00, 0x00, 0xEF}, 4, 0}, {0x2B, {0x00, 0x00, 0x01, 0x27}, 4, 0},
    {0x66, {0x2C}, 1, 0}, {0x67, {0x18}, 1, 0}, {0x68, {0x3E}, 1, 0}, {0xCA, {0x0E}, 1, 0},
    {0xE8, {0xF0}, 1, 0}, {0xCB, {0x06}, 1, 0}, {0xB6, {0x5C, 0x40, 0x40}, 3, 0}, {0xCC, {0x33}, 1, 0},
    {0xCD, {0x33}, 1, 0}, {0x11, {0}, 0, 80}, {0xE8, {0xA0}, 1, 0}, {0xE8, {0xF0}, 1, 0},
    {0xFE, {0}, 0, 0}, {0xEE, {0}, 0, 0}, {0x29, {0}, 0, 0}, {0x2C, {0}, 0, 10},
};

static bool color_done_cb(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *edata, void *user_ctx)
{
    (void)io;
    (void)edata;
    lv_display_flush_ready((lv_display_t *)user_ctx);
    return false;
}

static void flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
    (void)disp;
    int w = area->x2 - area->x1 + 1;
    int h = area->y2 - area->y1 + 1;
    uint8_t col[4] = { (uint8_t)(area->x1 >> 8), (uint8_t)area->x1,
                       (uint8_t)(area->x2 >> 8), (uint8_t)area->x2 };
    uint8_t row[4] = { (uint8_t)(area->y1 >> 8), (uint8_t)area->y1,
                       (uint8_t)(area->y2 >> 8), (uint8_t)area->y2 };

    /* GC9309 expects the high byte of each RGB565 pixel first while the
       ESP32 stores it little-endian: swap before handing the buffer to DMA. */
    lv_draw_sw_rgb565_swap(px_map, (uint32_t)w * h);

    esp_lcd_panel_io_tx_param(s_io, 0x2A, col, sizeof(col));
    esp_lcd_panel_io_tx_param(s_io, 0x2B, row, sizeof(row));
    esp_lcd_panel_io_tx_color(s_io, 0x2C, px_map, (size_t)w * h * 2);
}

static void tick_cb(void *arg)
{
    (void)arg;
    lv_tick_inc(1);
}

static void panel_reset(void)
{
    gpio_set_level(WOCI_PIN_LCD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(WOCI_PIN_LCD_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(WOCI_PIN_LCD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(120));
}

static esp_err_t panel_init(void)
{
    spi_bus_config_t bus = {
        .sclk_io_num = WOCI_PIN_LCD_SCK,
        .mosi_io_num = WOCI_PIN_LCD_MOSI,
        .miso_io_num = GPIO_NUM_NC,
        .quadwp_io_num = GPIO_NUM_NC,
        .quadhd_io_num = GPIO_NUM_NC,
        .max_transfer_sz = DRAW_BUF_SIZE,
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(LCD_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "spi bus");

    esp_lcd_panel_io_spi_config_t io = {
        .dc_gpio_num = WOCI_PIN_LCD_DC,
        .cs_gpio_num = WOCI_PIN_LCD_CS,
        .pclk_hz = LCD_PCLK_HZ,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .spi_mode = 0,
        .trans_queue_depth = 10,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_HOST, &io, &s_io), TAG, "panel io");

    esp_lcd_panel_io_callbacks_t cbs = { .on_color_trans_done = color_done_cb };
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_register_event_callbacks(s_io, &cbs, s_disp), TAG, "panel cb");

    gpio_config_t rst = {
        .pin_bit_mask = (1ULL << WOCI_PIN_LCD_RST),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&rst);
    panel_reset();

    for (size_t i = 0; i < sizeof(s_init_cmds) / sizeof(s_init_cmds[0]); i++) {
        const lcd_cmd_t *c = &s_init_cmds[i];
        esp_lcd_panel_io_tx_param(s_io, c->cmd, c->len ? (void *)c->data : NULL, c->len);
        if (c->delay_ms) vTaskDelay(pdMS_TO_TICKS(c->delay_ms));
    }
    return ESP_OK;
}

esp_err_t display_init(void)
{
    lv_init();

    s_disp = lv_display_create(WOCI_LCD_H_RES, WOCI_LCD_V_RES);
    if (!s_disp) return ESP_ERR_NO_MEM;

    lv_display_set_color_format(s_disp, LV_COLOR_FORMAT_RGB565);

    s_buf1 = heap_caps_malloc(DRAW_BUF_SIZE, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    s_buf2 = heap_caps_malloc(DRAW_BUF_SIZE, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!s_buf1 || !s_buf2) {
        ESP_LOGE(TAG, "LVGL draw buffers alloc failed");
        return ESP_ERR_NO_MEM;
    }
    lv_display_set_buffers(s_disp, s_buf1, s_buf2, DRAW_BUF_SIZE, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(s_disp, flush_cb);

    esp_err_t err = panel_init();
    if (err != ESP_OK) return err;

    const esp_timer_create_args_t ta = { .callback = tick_cb, .name = "lv_tick" };
    esp_timer_create(&ta, &s_tick);
    esp_timer_start_periodic(s_tick, 1000);

    ESP_LOGI(TAG, "GC9309 240x296 ready (SPI %d MHz)", LCD_PCLK_HZ / 1000000);
    return ESP_OK;
}

lv_display_t *display_lvgl(void)
{
    return s_disp;
}

void display_set_backlight(int percent)
{
    board_backlight_set(percent);
}
