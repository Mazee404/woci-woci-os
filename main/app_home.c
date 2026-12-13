#include "app.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "ble_hid.h"
#include "board.h"
#include "esp_log.h"
#include "net.h"
#include "os.h"
#include "settings.h"
#include "ui.h"
#include "weather.h"

static const char *TAG = "home";

static ui_list_t s_list;
static lv_obj_t *s_scr;
static lv_obj_t *s_clock;
static lv_obj_t *s_date;
static lv_obj_t *s_weather;
static lv_obj_t *s_bt;
static lv_obj_t *s_wifi;
static lv_obj_t *s_batt;
static lv_timer_t *s_timer;

enum {
    ROW_MUSIC = 0,
    ROW_CAMERA,
    ROW_WEATHER,
    ROW_SETTINGS,
    ROW_SLEEP,
};

static void open_row(int idx)
{
    switch (idx) {
    case ROW_MUSIC:    os_open(&app_music); break;
    case ROW_CAMERA:   os_open(&app_camera); break;
    case ROW_WEATHER:  os_open(&app_weather); break;
    case ROW_SETTINGS: os_open(&app_settings); break;
    case ROW_SLEEP:    os_sleep_now(); break;
    default: break;
    }
}

static void row_clicked(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    ui_list_select(&s_list, idx, false);
    open_row(idx);
}

static void clock_tap(lv_event_t *e)
{
    (void)e;
    os_open(&app_clock);
}

static void home_rot(int delta)
{
    ui_list_rotate(&s_list, delta);
}

static void home_confirm(void)
{
    open_row(ui_list_selected(&s_list));
}

static void weather_text(char *buf, size_t cap)
{
    weather_t w;
    weather_get(&w);
    if (!w.valid) {
        snprintf(buf, cap, "Weather --");
        return;
    }

    settings_t *cfg = settings();
    int idx = cfg->weather_loc;
    if (idx < 0 || idx >= WEATHER_LOC_COUNT) idx = 0;
    char city[24];
    const char *name = WEATHER_LOCATIONS[idx].name;
    const char *comma = strchr(name, ',');
    size_t n = comma ? (size_t)(comma - name) : strlen(name);
    if (n >= sizeof(city)) n = sizeof(city) - 1;
    memcpy(city, name, n);
    city[n] = '\0';

    snprintf(buf, cap, "%d C  %s - %s", (int)lroundf(w.temp_c),
             weather_short(w.code), city);
}

static void home_tick(lv_timer_t *t)
{
    (void)t;

    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);

    char buf[64];
    strftime(buf, sizeof(buf), "%H:%M", &lt);
    lv_label_set_text(s_clock, buf);

    strftime(buf, sizeof(buf), "%a %d %b", &lt);
    lv_label_set_text(s_date, buf);

    weather_text(buf, sizeof(buf));
    lv_label_set_text(s_weather, buf);

    float volts;
    int pct = 0;
    if (battery_read(&volts, &pct)) {
        snprintf(buf, sizeof(buf), "%d%%", pct);
    } else {
        snprintf(buf, sizeof(buf), "--");
    }
    lv_label_set_text(s_batt, buf);
    lv_obj_set_style_text_color(s_wifi, ui_col(net_connected() ? UI_OK : UI_MUTED), 0);
    lv_obj_set_style_text_color(s_bt, ui_col(ble_hid_connected() ? UI_ACCENT : UI_MUTED), 0);

    weather_t w;
    weather_get(&w);
    if (net_connected() && (!w.valid || (w.updated > 0 && now - w.updated > 1800))) {
        weather_refresh_async();
    }
}

static void home_deleted(lv_event_t *e)
{
    (void)e;
    if (s_timer) {
        lv_timer_del(s_timer);
        s_timer = NULL;
    }
}

static void home_enter(void)
{
    s_scr = lv_obj_create(NULL);
    lv_obj_remove_style_all(s_scr);
    lv_obj_set_size(s_scr, WOCI_LCD_H_RES, WOCI_LCD_V_RES);
    lv_obj_set_style_bg_color(s_scr, ui_col(UI_BG), 0);
    lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_scr, home_deleted, LV_EVENT_DELETE, NULL);

    lv_obj_t *hdr = lv_obj_create(s_scr);
    lv_obj_remove_style_all(hdr);
    lv_obj_set_size(hdr, LV_SIZE_CONTENT, 20);
    lv_obj_align(hdr, LV_ALIGN_TOP_MID, 0, 4);
    lv_obj_clear_flag(hdr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(hdr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(hdr, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(hdr, 8, 0);

    s_bt = ui_label(hdr, LV_SYMBOL_BLUETOOTH, &lv_font_montserrat_14, UI_MUTED);
    s_wifi = ui_label(hdr, LV_SYMBOL_WIFI, &lv_font_montserrat_14, UI_MUTED);
    s_batt = ui_label(hdr, "--", &lv_font_montserrat_14, UI_TEXT);

    s_clock = ui_label(s_scr, "00:00", &lv_font_montserrat_48, UI_TEXT);
    lv_obj_align(s_clock, LV_ALIGN_TOP_MID, 0, 26);
    lv_obj_add_flag(s_clock, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_clock, clock_tap, LV_EVENT_CLICKED, NULL);

    s_date = ui_label(s_scr, "---", &lv_font_montserrat_14, UI_MUTED);
    lv_obj_align(s_date, LV_ALIGN_TOP_MID, 0, 88);

    s_weather = ui_label(s_scr, "Weather --", &lv_font_montserrat_14, UI_ACCENT2);
    lv_obj_align(s_weather, LV_ALIGN_TOP_MID, 0, 106);

    /* Exactly three rows fit: 3 * 54 + 2 * 5 = 172. */
    ui_list_create(&s_list, s_scr, 54, 5);
    lv_obj_set_size(s_list.box, 224, 172);
    lv_obj_set_pos(s_list.box, 8, 124);

    ui_list_add(&s_list, LV_SYMBOL_AUDIO, "Music", "", row_clicked, (void *)(intptr_t)ROW_MUSIC);
    ui_list_add(&s_list, LV_SYMBOL_VIDEO, "Remote Camera", "", row_clicked, (void *)(intptr_t)ROW_CAMERA);
    ui_list_add(&s_list, LV_SYMBOL_TINT, "Weather", "", row_clicked, (void *)(intptr_t)ROW_WEATHER);
    ui_list_add(&s_list, LV_SYMBOL_SETTINGS, "Settings", "", row_clicked, (void *)(intptr_t)ROW_SETTINGS);
    ui_list_add(&s_list, LV_SYMBOL_POWER, "Sleep Now", "", row_clicked, (void *)(intptr_t)ROW_SLEEP);

    ui_list_select(&s_list, 0, false);
    os_set_input(home_rot, home_confirm);
    os_show(s_scr);

    home_tick(NULL);
    s_timer = lv_timer_create(home_tick, 1000, NULL);

    if (net_connected()) weather_refresh_async();
    ESP_LOGI(TAG, "home ready");
}

const app_t app_home = {
    .name = "Home",
    .enter = home_enter,
};
