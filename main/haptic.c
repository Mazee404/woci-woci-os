#include "haptic.h"

#include "board.h"
#include "driver/ledc.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "settings.h"

static const char *TAG = "haptic";

#define HAPTIC_LEDC_MODE   LEDC_LOW_SPEED_MODE
#define HAPTIC_LEDC_TIMER  LEDC_TIMER_1
#define HAPTIC_LEDC_CHAN   LEDC_CHANNEL_1
#define HAPTIC_RES_BITS    LEDC_TIMER_10_BIT
#define HAPTIC_MAX_DUTY    1023u

static esp_timer_handle_t s_off_timer;
static bool s_ready;

static void motor_off(void *arg)
{
    (void)arg;
    ledc_set_duty(HAPTIC_LEDC_MODE, HAPTIC_LEDC_CHAN, 0);
    ledc_update_duty(HAPTIC_LEDC_MODE, HAPTIC_LEDC_CHAN);
}

static uint32_t level_duty(void)
{
    settings_t *cfg = settings();
    int lvl = cfg->haptic_level;
    if (lvl < 1) lvl = 1;
    if (lvl > 5) lvl = 5;
    /* The coin motor needs a strong start to overcome its own inertia:
       55% .. 100% of full scale instead of 20% .. 100%. */
    return (uint32_t)((55 + (lvl - 1) * 11) * (int)HAPTIC_MAX_DUTY / 100);
}

static void buzz(uint32_t ms)
{
    if (!s_ready) return;
    settings_t *cfg = settings();
    if (!cfg->haptic_enabled || cfg->haptic_level <= 0) return;

    ledc_set_duty(HAPTIC_LEDC_MODE, HAPTIC_LEDC_CHAN, level_duty());
    ledc_update_duty(HAPTIC_LEDC_MODE, HAPTIC_LEDC_CHAN);

    esp_timer_stop(s_off_timer);
    esp_timer_start_once(s_off_timer, (uint64_t)ms * 1000ULL);
}

esp_err_t haptic_init(void)
{
    ledc_timer_config_t timer = {
        .speed_mode = HAPTIC_LEDC_MODE,
        .duty_resolution = HAPTIC_RES_BITS,
        .timer_num = HAPTIC_LEDC_TIMER,
        .freq_hz = 20000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    esp_err_t err = ledc_timer_config(&timer);
    if (err != ESP_OK) return err;

    ledc_channel_config_t chan = {
        .gpio_num = WOCI_PIN_VIB,
        .speed_mode = HAPTIC_LEDC_MODE,
        .channel = HAPTIC_LEDC_CHAN,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = HAPTIC_LEDC_TIMER,
        .duty = 0,
        .hpoint = 0,
    };
    err = ledc_channel_config(&chan);
    if (err != ESP_OK) return err;

    const esp_timer_create_args_t args = {
        .callback = motor_off,
        .name = "haptic_off",
    };
    err = esp_timer_create(&args, &s_off_timer);
    if (err != ESP_OK) return err;

    s_ready = true;
    ESP_LOGI(TAG, "vibration motor ready (GPIO%d)", WOCI_PIN_VIB);
    return ESP_OK;
}

void haptic_tick(void)
{
    /* 18 ms was too short for the motor to spin up and be felt. */
    buzz(35);
}

void haptic_buzz(uint32_t ms)
{
    buzz(ms);
}

void haptic_apply(void)
{
    settings_t *cfg = settings();
    ESP_LOGI(TAG, "haptic %s level %d", cfg->haptic_enabled ? "on" : "off",
             (int)cfg->haptic_level);
}
