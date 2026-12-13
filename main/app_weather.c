#include "app.h"

#include <math.h>
#include <stdio.h>
#include <time.h>
#include "esp_log.h"
#include "net.h"
#include "os.h"
#include "settings.h"
#include "ui.h"
#include "weather.h"

static const char *TAG = "weather_app";

static lv_obj_t *s_loc;
static lv_obj_t *s_temp;
static lv_obj_t *s_desc;
static lv_obj_t *s_info;
static lv_timer_t *s_timer;

static void refill(void)
{
    settings_t *cfg = settings();
    int idx = cfg->weather_loc;
    if (idx < 0 || idx >= WEATHER_LOC_COUNT) idx = 0;

    lv_label_set_text(s_loc, WEATHER_LOCATIONS[idx].name);

    weather_t w;
    weather_get(&w);
    if (w.valid) {
        static char buf[24];
        snprintf(buf, sizeof(buf), "%d C", (int)lroundf(w.temp_c));
        lv_label_set_text(s_temp, buf);
        lv_label_set_text(s_desc, weather_desc(w.code));

        char when[32] = "--";
        if (w.updated > 0) {
            struct tm lt;
            localtime_r(&w.updated, &lt);
            strftime(when, sizeof(when), "%H:%M", &lt);
        }
        static char info[64];
        snprintf(info, sizeof(info), "Updated %s", when);
        lv_label_set_text(s_info, info);
    } else {
        lv_label_set_text(s_temp, "--");
        lv_label_set_text(s_desc, net_connected() ? "No data yet" : "Connect Wi-Fi in Settings");
        lv_label_set_text(s_info, "");
    }
}

static void refresh_now(void)
{
    if (!net_connected()) {
        ui_toast("Connect Wi-Fi in Settings");
        return;
    }
    weather_refresh_async();
    ui_toast("Refreshing weather...");
}

static void refresh_cb(lv_event_t *e)
{
    (void)e;
    refresh_now();
}

static void weather_rot(int delta)
{
    if (delta == 0) return;
    settings_t *cfg = settings();
    int idx = cfg->weather_loc + (delta > 0 ? 1 : -1);
    if (idx < 0) idx = WEATHER_LOC_COUNT - 1;
    if (idx >= WEATHER_LOC_COUNT) idx = 0;
    cfg->weather_loc = idx;
    settings_save();
    refill();
    if (net_connected()) weather_refresh_async();
}

static void weather_confirm(void)
{
    refresh_now();
}

static void weather_tick(lv_timer_t *t)
{
    (void)t;
    refill();
}

static void weather_deleted(lv_event_t *e)
{
    (void)e;
    if (s_timer) {
        lv_timer_del(s_timer);
        s_timer = NULL;
    }
}

static void weather_enter(void)
{
    lv_obj_t *scr = ui_screen("Weather", true);
    lv_obj_t *c = ui_content(scr);
    lv_obj_add_event_cb(scr, weather_deleted, LV_EVENT_DELETE, NULL);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(c, 6, 0);

    s_loc = ui_label(c, "Koper, Slovenia", &lv_font_montserrat_20, UI_TEXT);
    lv_obj_set_width(s_loc, LV_PCT(100));
    lv_obj_set_style_text_align(s_loc, LV_TEXT_ALIGN_CENTER, 0);

    s_temp = ui_label(c, "--", &lv_font_montserrat_48, UI_ACCENT2);
    lv_obj_set_width(s_temp, LV_PCT(100));
    lv_obj_set_style_text_align(s_temp, LV_TEXT_ALIGN_CENTER, 0);

    s_desc = ui_label(c, "--", &lv_font_montserrat_20, UI_TEXT);
    lv_obj_set_width(s_desc, LV_PCT(100));
    lv_obj_set_style_text_align(s_desc, LV_TEXT_ALIGN_CENTER, 0);

    s_info = ui_label(c, "", &lv_font_montserrat_14, UI_MUTED);
    lv_obj_set_width(s_info, LV_PCT(100));
    lv_obj_set_style_text_align(s_info, LV_TEXT_ALIGN_CENTER, 0);

    lv_obj_t *refresh = ui_button(c, "Refresh", UI_SURFACE2, UI_TEXT, refresh_cb, NULL);
    lv_obj_set_width(refresh, 150);
    lv_obj_set_height(refresh, 44);

    lv_obj_t *hint = ui_label(c, "Turn the encoder to change location.",
                              &lv_font_montserrat_14, UI_MUTED);
    lv_obj_set_width(hint, LV_PCT(100));
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);

    refill();
    os_set_input(weather_rot, weather_confirm);
    os_show(scr);

    if (net_connected()) weather_refresh_async();
    s_timer = lv_timer_create(weather_tick, 2000, NULL);
    ESP_LOGI(TAG, "weather screen");
}

const app_t app_weather = {
    .name = "Weather",
    .enter = weather_enter,
};
