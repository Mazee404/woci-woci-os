#include "board.h"

#include <string.h>
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "board";

static i2c_master_bus_handle_t s_i2c;
static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_adc_cali;
static bool s_adc_cal_ready;
static int s_backlight = 80;

/* Simple Li-ion discharge curve (volts -> percent). */
static const struct { float v; int p; } s_curve[] = {
    { 4.20f, 100 }, { 4.10f, 90 }, { 4.00f, 80 }, { 3.92f, 70 },
    { 3.85f, 60 },  { 3.80f, 50 }, { 3.75f, 40 }, { 3.70f, 30 },
    { 3.65f, 20 },  { 3.58f, 10 }, { 3.45f,  5 }, { 3.30f,  0 },
};

static void backlight_pwm_init(void)
{
    ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = 5000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ledc_timer_config(&timer);

    ledc_channel_config_t ch = {
        .gpio_num = WOCI_PIN_LCD_BACKLIGHT,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0,
        .hpoint = 0,
    };
    ledc_channel_config(&ch);
}

void board_backlight_set(int percent)
{
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    s_backlight = percent;
    uint32_t duty = (uint32_t)((1023 * percent) / 100);
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

void board_backlight_on(bool on)
{
    board_backlight_set(on ? (s_backlight ? s_backlight : 80) : 0);
}

static void battery_init(void)
{
    adc_oneshot_unit_init_cfg_t unit = { .unit_id = ADC_UNIT_1 };
    if (adc_oneshot_new_unit(&unit, &s_adc) != ESP_OK) {
        ESP_LOGW(TAG, "ADC init failed");
        return;
    }
    adc_oneshot_chan_cfg_t ch = {
        .bitwidth = ADC_BITWIDTH_DEFAULT,
        .atten = ADC_ATTEN_DB_12,
    };
    adc_oneshot_config_channel(s_adc, ADC_CHANNEL_0, &ch);

    adc_cali_curve_fitting_config_t cal = {
        .unit_id = ADC_UNIT_1,
        .chan = ADC_CHANNEL_0,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    s_adc_cal_ready = adc_cali_create_scheme_curve_fitting(&cal, &s_adc_cali) == ESP_OK;

    gpio_config_t io = {
        .pin_bit_mask = (1ULL << WOCI_PIN_BAT_CHARGE),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);
}

bool battery_read(float *volts, int *percent)
{
    if (!s_adc) return false;

    int sum_mv = 0, n = 0;
    for (int i = 0; i < 16; i++) {
        int raw = 0, mv = 0;
        if (adc_oneshot_read(s_adc, ADC_CHANNEL_0, &raw) != ESP_OK) continue;
        if (s_adc_cal_ready) {
            if (adc_cali_raw_to_voltage(s_adc_cali, raw, &mv) != ESP_OK) continue;
        } else {
            mv = (raw * 3300) / 4095;
        }
        sum_mv += mv;
        n++;
    }
    if (n == 0) return false;

    float adc_v = (float)sum_mv / (float)n / 1000.0f;
    /* Divider: 100k upper, 137k lower -> ratio 0.57806 */
    float v = adc_v / 0.57806f;

    int p = 0;
    if (v >= s_curve[0].v) p = 100;
    else if (v <= s_curve[sizeof(s_curve)/sizeof(s_curve[0]) - 1].v) p = 0;
    else {
        for (size_t i = 0; i + 1 < sizeof(s_curve)/sizeof(s_curve[0]); i++) {
            if (v <= s_curve[i].v && v >= s_curve[i + 1].v) {
                float t = (v - s_curve[i + 1].v) / (s_curve[i].v - s_curve[i + 1].v);
                p = s_curve[i + 1].p + (int)(t * (s_curve[i].p - s_curve[i + 1].p));
                break;
            }
        }
    }

    if (volts) *volts = v;
    if (percent) *percent = p;
    return true;
}

bool battery_charging(void)
{
    /* CHAR is open-drain / active low on the charge controller. */
    return gpio_get_level(WOCI_PIN_BAT_CHARGE) == 0;
}

static esp_err_t i2c_init(void)
{
    i2c_master_bus_config_t cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = WOCI_PIN_I2C_SDA,
        .scl_io_num = WOCI_PIN_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    return i2c_new_master_bus(&cfg, &s_i2c);
}

esp_err_t board_init(void)
{
    gpio_config_t out = {
        .pin_bit_mask = (1ULL << WOCI_PIN_PERIPHERAL_PWR) |
                        (1ULL << WOCI_PIN_LCD_POWER) |
                        (1ULL << WOCI_PIN_TOUCH_RST),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&out);

    /* Rails first, exactly like the vendor init sequence. */
    gpio_set_level(WOCI_PIN_PERIPHERAL_PWR, 1);
    vTaskDelay(pdMS_TO_TICKS(30));
    gpio_set_level(WOCI_PIN_LCD_POWER, 0);      /* active low enable */
    vTaskDelay(pdMS_TO_TICKS(30));

    backlight_pwm_init();
    board_backlight_set(0);

    gpio_set_level(WOCI_PIN_TOUCH_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(200));
    gpio_set_level(WOCI_PIN_TOUCH_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(300));

    ESP_ERROR_CHECK(i2c_init());
    battery_init();

    ESP_LOGI(TAG, "woci board ready (ESP32-S3R8, 240x296 GC9309)");
    return ESP_OK;
}

i2c_master_bus_handle_t board_i2c_bus(void)
{
    return s_i2c;
}

void board_sleep_wakeup_config(void)
{
    /* A touch is signalled by a level change on the AXS5106L INT line.
       Arm the wake on the opposite of the current level like the vendor
       example, otherwise the line can already be at the armed level and
       light sleep would return at once (or never). */
    int touch_level = gpio_get_level(WOCI_PIN_TOUCH_INT);
    gpio_wakeup_disable(WOCI_PIN_TOUCH_INT);
    gpio_wakeup_enable(WOCI_PIN_TOUCH_INT,
                       touch_level ? GPIO_INTR_LOW_LEVEL : GPIO_INTR_HIGH_LEVEL);

    /* Buttons idle high, so a LOW level wake is a press. */
    gpio_wakeup_enable(WOCI_PIN_BOOT, GPIO_INTR_LOW_LEVEL);
    gpio_wakeup_enable(WOCI_PIN_ENC_BTN, GPIO_INTR_LOW_LEVEL);

    esp_sleep_enable_gpio_wakeup();
    ESP_LOGI(TAG, "wake armed: touch level %d, BOOT and encoder", touch_level);
}

void board_light_sleep(void)
{
    board_backlight_set(0);
    board_sleep_wakeup_config();
    ESP_LOGI(TAG, "entering light sleep (touch/BUTTON to wake)");
    esp_light_sleep_start();
    esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
    ESP_LOGI(TAG, "woke up (cause=%d)", (int)cause);
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    gpio_wakeup_disable(WOCI_PIN_TOUCH_INT);
    board_backlight_set(s_backlight ? s_backlight : 80);
}

const char *board_chip_name(void)
{
    return "ESP32-S3R8";
}
