#include "settings.h"

#include <string.h>
#include <stdlib.h>
#include <time.h>
#include "nvs.h"
#include "nvs_flash.h"
#include "esp_log.h"

static const char *TAG = "settings";
static settings_t s_cfg;

const char *const TZ_NAMES[] = {
    "UTC", "Ljubljana", "Rome", "London", "New York", "Tokyo", "Sydney"
};
const char *const TZ_POSIX[] = {
    "UTC0",
    "CET-1CEST,M3.5.0,M10.5.0/3",   /* Europe/Ljubljana */
    "CET-1CEST,M3.5.0,M10.5.0/3",   /* Europe/Rome */
    "GMT0BST,M3.5.0/1,M10.5.0",     /* Europe/London */
    "EST5EDT,M3.2.0,M11.1.0",       /* America/New_York */
    "JST-9",                        /* Asia/Tokyo */
    "AEST-10AEDT,M10.1.0,M4.1.0/3"  /* Australia/Sydney */
};
const int TZ_COUNT = sizeof(TZ_NAMES) / sizeof(TZ_NAMES[0]);

void settings_defaults(void)
{
    memset(&s_cfg, 0, sizeof(s_cfg));
    s_cfg.magic = SETTINGS_MAGIC;
    s_cfg.sleep_sec = 0;        /* never sleep automatically */
    s_cfg.tz = 1;                /* Europe/Ljubljana */
    s_cfg.weather_loc = 0;       /* Koper, Slovenia */
    s_cfg.theme = THEME_DARK;
    s_cfg.brightness = 80;
    s_cfg.shutter_key = SHUTTER_VOLUME_UP;
    s_cfg.haptic_enabled = 1;
    s_cfg.haptic_level = 3;
}

void settings_load(void)
{
    settings_defaults();

    nvs_handle_t h;
    if (nvs_open("wocios", NVS_READONLY, &h) != ESP_OK) {
        ESP_LOGI(TAG, "no save yet, defaults");
        return;
    }

    size_t len = sizeof(s_cfg);
    settings_t tmp;
    if (nvs_get_blob(h, "cfg", &tmp, &len) == ESP_OK && len == sizeof(tmp) &&
        tmp.magic == SETTINGS_MAGIC) {
        s_cfg = tmp;
    }
    nvs_close(h);

    if (s_cfg.tz < 0 || s_cfg.tz >= TZ_COUNT) s_cfg.tz = 1;
    if (s_cfg.brightness < 10 || s_cfg.brightness > 100) s_cfg.brightness = 80;
    if (s_cfg.sleep_sec < 0) s_cfg.sleep_sec = 120;
    if (s_cfg.shutter_key > SHUTTER_ENTER) s_cfg.shutter_key = SHUTTER_VOLUME_UP;
    if (s_cfg.haptic_enabled > 1) s_cfg.haptic_enabled = 1;
    if (s_cfg.haptic_level < 1 || s_cfg.haptic_level > 5) s_cfg.haptic_level = 3;
}

settings_t *settings(void)
{
    return &s_cfg;
}

void settings_save(void)
{
    nvs_handle_t h;
    if (nvs_open("wocios", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_blob(h, "cfg", &s_cfg, sizeof(s_cfg));
    nvs_commit(h);
    nvs_close(h);
}

void settings_apply_tz(void)
{
    int tz = s_cfg.tz;
    if (tz < 0 || tz >= TZ_COUNT) tz = 1;
    setenv("TZ", TZ_POSIX[tz], 1);
    tzset();
}
