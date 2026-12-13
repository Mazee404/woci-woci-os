#include "app.h"

#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include "audio.h"
#include "ble_hid.h"
#include "board.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "haptic.h"
#include "net.h"
#include "os.h"
#include "rtc.h"
#include "settings.h"
#include "touch.h"
#include "ui.h"
#include "weather.h"


static ui_list_t s_list;
static ui_list_t s_loc_list;
static ui_list_t s_dt_list;

enum {
    ROW_WIFI = 0,
    ROW_BT,
    ROW_DATETIME,
    ROW_WEATHER,
    ROW_TZ,
    ROW_BRIGHT,
    ROW_SLEEP,
    ROW_HAPTIC,
    ROW_HAPTIC_LEVEL,
    ROW_SHUTTER,
    ROW_AUDIO,
    ROW_INPUT_TEST,
    ROW_ABOUT,
};

static const int s_bright_levels[] = { 40, 60, 80, 100 };
static const int s_sleep_levels[] = { 30, 60, 120, 300, 0 };

static void sleep_text(char *buf, size_t cap)
{
    int s = settings()->sleep_sec;
    if (s <= 0) snprintf(buf, cap, "Never");
    else if (s < 60) snprintf(buf, cap, "%d sec", s);
    else snprintf(buf, cap, "%d min", s / 60);
}

static void refresh_subs(void)
{
    settings_t *cfg = settings();

    ui_list_update_sub(&s_list, ROW_WIFI, net_connected() ? net_ip() : "Not connected");
    ui_list_update_sub(&s_list, ROW_BT,
                       ble_hid_connected() ? "Phone connected" : "Search: woci watch");

    char dt[48];
    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);
    strftime(dt, sizeof(dt), "%a %d %b  %H:%M", &lt);
    ui_list_update_sub(&s_list, ROW_DATETIME, dt);

    if (cfg->weather_loc >= 0 && cfg->weather_loc < WEATHER_LOC_COUNT) {
        ui_list_update_sub(&s_list, ROW_WEATHER, WEATHER_LOCATIONS[cfg->weather_loc].name);
    }
    ui_list_update_sub(&s_list, ROW_TZ, TZ_NAMES[cfg->tz]);

    char b[16];
    snprintf(b, sizeof(b), "%d%%", cfg->brightness);
    ui_list_update_sub(&s_list, ROW_BRIGHT, b);

    char sl[16];
    sleep_text(sl, sizeof(sl));
    ui_list_update_sub(&s_list, ROW_SLEEP, sl);

    ui_list_update_sub(&s_list, ROW_HAPTIC, cfg->haptic_enabled ? "On" : "Off");
    snprintf(b, sizeof(b), "%d / 5", (int)cfg->haptic_level);
    ui_list_update_sub(&s_list, ROW_HAPTIC_LEVEL, b);

    ui_list_update_sub(&s_list, ROW_SHUTTER,
                       cfg->shutter_key == SHUTTER_ENTER ? "Enter" : "Volume Up");
}

static void cycle_tz(void)
{
    settings_t *cfg = settings();
    cfg->tz = (cfg->tz + 1) % TZ_COUNT;
    settings_apply_tz();
    settings_save();
}

static void cycle_brightness(void)
{
    settings_t *cfg = settings();
    int n = sizeof(s_bright_levels) / sizeof(s_bright_levels[0]);
    int i = 0;
    for (; i < n; i++) if (s_bright_levels[i] == cfg->brightness) break;
    i = (i + 1) % n;
    cfg->brightness = (uint8_t)s_bright_levels[i];
    board_backlight_set(cfg->brightness);
    settings_save();
}

static void cycle_sleep(void)
{
    settings_t *cfg = settings();
    int n = sizeof(s_sleep_levels) / sizeof(s_sleep_levels[0]);
    int i = 0;
    for (; i < n; i++) if (s_sleep_levels[i] == cfg->sleep_sec) break;
    i = (i + 1) % n;
    cfg->sleep_sec = s_sleep_levels[i];
    settings_save();
}

static void toggle_haptic(void)
{
    settings_t *cfg = settings();
    cfg->haptic_enabled = cfg->haptic_enabled ? 0 : 1;
    settings_save();
    haptic_apply();
    if (cfg->haptic_enabled) haptic_tick();
}

static void cycle_haptic_level(void)
{
    settings_t *cfg = settings();
    cfg->haptic_level = (cfg->haptic_level % 5) + 1;
    settings_save();
    haptic_apply();
    haptic_buzz(60);
}

static void toggle_shutter(void)
{
    settings_t *cfg = settings();
    cfg->shutter_key = cfg->shutter_key == SHUTTER_ENTER ? SHUTTER_VOLUME_UP : SHUTTER_ENTER;
    settings_save();
}

/* --- Bluetooth ------------------------------------------------------- */
static lv_obj_t *s_bt_scr;
static lv_obj_t *s_bt_status;
static lv_timer_t *s_bt_timer;
static ui_list_t s_bt_list;

static void bt_status_tick(lv_timer_t *t)
{
    (void)t;
    if (!s_bt_status) return;
    if (ble_hid_connected()) {
        lv_label_set_text(s_bt_status, "Connected to phone");
        lv_obj_set_style_text_color(s_bt_status, ui_col(UI_OK), 0);
    } else {
        lv_label_set_text(s_bt_status, "Ready to pair");
        lv_obj_set_style_text_color(s_bt_status, ui_col(UI_ACCENT), 0);
    }
}

static void bt_deleted(lv_event_t *e)
{
    if (lv_event_get_target(e) != s_bt_scr) return;
    s_bt_scr = NULL;
    s_bt_status = NULL;
    if (s_bt_timer) {
        lv_timer_del(s_bt_timer);
        s_bt_timer = NULL;
    }
}

static void bt_pair_cb(lv_event_t *e)
{
    (void)e;
    ble_hid_restart_advertising();
    ui_toast("Pairing mode: search woci watch");
    bt_status_tick(NULL);
}

static void bt_forget_cb(lv_event_t *e)
{
    (void)e;
    ble_hid_forget_phones();
    ui_toast("Paired phone removed");
    bt_status_tick(NULL);
}

static void bt_rot(int delta)
{
    ui_list_rotate(&s_bt_list, delta);
}

static void bt_confirm(void)
{
    if (ui_list_selected(&s_bt_list) == 0) bt_pair_cb(NULL);
    else bt_forget_cb(NULL);
}

static void bt_enter(void)
{
    s_bt_scr = ui_screen("Bluetooth", true);
    lv_obj_add_event_cb(s_bt_scr, bt_deleted, LV_EVENT_DELETE, NULL);
    lv_obj_t *c = ui_content(s_bt_scr);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(c, 6, 0);
    lv_obj_set_style_pad_all(c, 6, 0);

    s_bt_status = ui_label(c, "Ready to pair", &lv_font_montserrat_20, UI_ACCENT);
    lv_obj_set_width(s_bt_status, LV_PCT(100));
    lv_obj_set_style_text_align(s_bt_status, LV_TEXT_ALIGN_CENTER, 0);

    lv_obj_t *name = ui_label(c, BLE_HID_DEVICE_NAME, &lv_font_montserrat_28, UI_TEXT);
    lv_obj_set_width(name, LV_PCT(100));
    lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);

    lv_obj_t *hint = ui_label(c,
        "Bluetooth menu on your phone.\nPick \"" BLE_HID_DEVICE_NAME "\" to pair.",
        &lv_font_montserrat_14, UI_MUTED);
    lv_obj_set_width(hint, LV_PCT(100));
    lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);

    ui_list_create(&s_bt_list, c, 48, 6);
    ui_list_add(&s_bt_list, LV_SYMBOL_BLUETOOTH, "Pairing mode", "Advertise as woci watch",
                bt_pair_cb, NULL);
    ui_list_add(&s_bt_list, LV_SYMBOL_CLOSE, "Forget phone", "Remove paired device",
                bt_forget_cb, NULL);
    ui_list_select(&s_bt_list, 0, false);

    os_set_input(bt_rot, bt_confirm);
    os_show(s_bt_scr);
    bt_status_tick(NULL);
    s_bt_timer = lv_timer_create(bt_status_tick, 1000, NULL);
}

/* --- Audio test ------------------------------------------------------ */
static lv_obj_t *s_audio_status;

static void audio_speaker_cb(lv_event_t *e)
{
    (void)e;
    if (audio_speaker_test() == ESP_OK) ui_toast("Chime played");
    else ui_toast("Speaker test failed");
}

static void audio_record_cb(lv_event_t *e)
{
    (void)e;
    if (s_audio_status) {
        lv_label_set_text(s_audio_status, "Recording 2 s: speak now...");
        lv_obj_set_style_text_color(s_audio_status, ui_col(UI_ACCENT2), 0);
        lv_refr_now(NULL);
    }

    esp_err_t err = audio_record_playback();

    if (s_audio_status) {
        lv_label_set_text(s_audio_status,
                          err == ESP_OK ? "Played back on the speaker"
                                        : "Record/playback failed");
        lv_obj_set_style_text_color(s_audio_status,
                                    ui_col(err == ESP_OK ? UI_OK : UI_ACCENT), 0);
    }
}

static void audio_rot(int delta)
{
    ui_list_rotate(&s_loc_list, delta);
}

static void audio_confirm(void)
{
    if (ui_list_selected(&s_loc_list) == 0) audio_speaker_cb(NULL);
    else audio_record_cb(NULL);
}

static void audio_enter(void)
{
    lv_obj_t *scr = ui_screen("Audio test", true);
    lv_obj_t *c = ui_content(scr);

    lv_obj_t *hint = ui_label(c, "Speaker on the back, microphone below the screen.",
                              &lv_font_montserrat_14, UI_MUTED);
    lv_obj_set_width(hint, LV_PCT(100));
    lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);

    s_audio_status = ui_label(c, " ", &lv_font_montserrat_14, UI_MUTED);
    lv_obj_set_width(s_audio_status, LV_PCT(100));
    lv_label_set_long_mode(s_audio_status, LV_LABEL_LONG_WRAP);

    ui_list_create(&s_loc_list, c, 54, 8);

    ui_list_add(&s_loc_list, LV_SYMBOL_AUDIO, "Test speaker", "Plays a chime",
                audio_speaker_cb, NULL);
    ui_list_add(&s_loc_list, LV_SYMBOL_VOLUME_MAX, "Record & play", "2 s voice loop",
                audio_record_cb, NULL);
    ui_list_select(&s_loc_list, 0, false);

    os_set_input(audio_rot, audio_confirm);
    os_show(scr);
}

/* --- Touch / input test --------------------------------------------- */
static lv_obj_t *s_touch_scr;
static lv_obj_t *s_touch_lbl;
static lv_timer_t *s_touch_timer;

static void touch_tick(lv_timer_t *t)
{
    (void)t;
    if (!s_touch_lbl) return;
    touch_state_t st;
    touch_get(&st);
    char b[80];
    if (st.pressed) {
        snprintf(b, sizeof(b), "PRESSED\nx = %u\ny = %u", st.x, st.y);
        lv_obj_set_style_text_color(s_touch_lbl, ui_col(UI_ACCENT), 0);
    } else if (st.x || st.y) {
        snprintf(b, sizeof(b), "released\nx = %u\ny = %u", st.x, st.y);
        lv_obj_set_style_text_color(s_touch_lbl, ui_col(UI_TEXT), 0);
    } else {
        snprintf(b, sizeof(b), "Touch the screen\nto test the panel");
        lv_obj_set_style_text_color(s_touch_lbl, ui_col(UI_MUTED), 0);
    }
    lv_label_set_text(s_touch_lbl, b);
}

static void touch_test_deleted(lv_event_t *e)
{
    if (lv_event_get_target(e) != s_touch_scr) return;
    s_touch_scr = NULL;
    s_touch_lbl = NULL;
    if (s_touch_timer) {
        lv_timer_del(s_touch_timer);
        s_touch_timer = NULL;
    }
}

static void touch_test_enter(void)
{
    s_touch_scr = ui_screen("Touch test", true);
    lv_obj_add_event_cb(s_touch_scr, touch_test_deleted, LV_EVENT_DELETE, NULL);
    lv_obj_t *c = ui_content(s_touch_scr);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    s_touch_lbl = ui_label(c, "Touch the screen\nto test the panel",
                           &lv_font_montserrat_20, UI_MUTED);
    lv_obj_set_width(s_touch_lbl, LV_PCT(100));
    lv_obj_set_style_text_align(s_touch_lbl, LV_TEXT_ALIGN_CENTER, 0);

    os_set_input(NULL, NULL);
    os_show(s_touch_scr);
    s_touch_timer = lv_timer_create(touch_tick, 80, NULL);
    touch_tick(NULL);
}

/* --- Manual date & time --------------------------------------------- */
static int s_hour, s_minute, s_day, s_month, s_year;

static const char *const MONTHS[] = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun",
    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
};

static int days_in_month(int month, int year)
{
    static const int dim[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (month == 2 && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0)) return 29;
    return dim[month - 1];
}

static void dt_update_labels(void)
{
    char b[16];

    snprintf(b, sizeof(b), "%02d", s_hour);
    ui_list_update_sub(&s_dt_list, 0, b);
    snprintf(b, sizeof(b), "%02d", s_minute);
    ui_list_update_sub(&s_dt_list, 1, b);
    snprintf(b, sizeof(b), "%02d", s_day);
    ui_list_update_sub(&s_dt_list, 2, b);
    ui_list_update_sub(&s_dt_list, 3, MONTHS[s_month - 1]);
    snprintf(b, sizeof(b), "%d", s_year);
    ui_list_update_sub(&s_dt_list, 4, b);
}

static void dt_load_now(void)
{
    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);
    s_hour = lt.tm_hour;
    s_minute = lt.tm_min;
    s_day = lt.tm_mday;
    s_month = lt.tm_mon + 1;
    s_year = lt.tm_year + 1900;
}

static void dt_save_and_back(void)
{
    int dim = days_in_month(s_month, s_year);
    if (s_day > dim) s_day = dim;

    struct tm t = { 0 };
    t.tm_year = s_year - 1900;
    t.tm_mon = s_month - 1;
    t.tm_mday = s_day;
    t.tm_hour = s_hour;
    t.tm_min = s_minute;
    t.tm_sec = 0;
    t.tm_isdst = -1;

    time_t tt = mktime(&t);
    if (tt != (time_t)-1) {
        struct timeval tv = { .tv_sec = tt, .tv_usec = 0 };
        settimeofday(&tv, NULL);
        rtc_set_utc(tt);
        ui_toast("Date & time saved");
    } else {
        ui_toast("Invalid date");
    }
    os_open(&app_settings);
}

static volatile bool s_sync_ok;

static void dt_sync_done(void *arg)
{
    (void)arg;
    if (s_sync_ok) {
        ui_toast("Time synced from internet");
        dt_load_now();
        dt_update_labels();
    } else {
        ui_toast("Internet sync failed");
    }
}

static void dt_sync_task(void *arg)
{
    (void)arg;
    s_sync_ok = net_sync_time(8000);
    lv_async_call(dt_sync_done, NULL);
    vTaskDelete(NULL);
}

static void dt_sync(void)
{
    if (!net_connected()) {
        ui_toast("Connect Wi-Fi first");
        return;
    }
    ui_toast("Syncing time...");
    xTaskCreate(dt_sync_task, "time_sync", 4096, NULL, 4, NULL);
}

static void dt_rot(int delta)
{
    int sel = ui_list_selected(&s_dt_list);
    if (delta == 0) return;

    switch (sel) {
    case 0:
        s_hour = (s_hour + delta + 24) % 24;
        break;
    case 1:
        s_minute = (s_minute + delta + 60) % 60;
        break;
    case 2: {
        int dim = days_in_month(s_month, s_year);
        s_day = (s_day - 1 + delta + dim) % dim + 1;
        break;
    }
    case 3:
        s_month = (s_month - 1 + delta + 12) % 12 + 1;
        if (s_day > days_in_month(s_month, s_year)) s_day = days_in_month(s_month, s_year);
        break;
    case 4:
        s_year += delta;
        if (s_year < 2024) s_year = 2024;
        if (s_year > 2099) s_year = 2099;
        break;
    default:
        return;
    }
    dt_update_labels();
}

static void dt_next(void)
{
    int sel = ui_list_selected(&s_dt_list);
    if (sel < 4) {
        ui_list_select(&s_dt_list, sel + 1, true);
    } else if (sel == 5) {
        dt_sync();
    } else if (sel == 6) {
        dt_save_and_back();
    }
}

static void dt_clicked(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    ui_list_select(&s_dt_list, idx, false);
    if (idx == 5) dt_sync();
    else if (idx == 6) dt_save_and_back();
}

static void dt_enter(void)
{
    dt_load_now();

    lv_obj_t *scr = ui_screen("Date & time", true);
    lv_obj_t *c = ui_content(scr);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

    ui_list_create(&s_dt_list, c, 46, 4);

    ui_list_add(&s_dt_list, LV_SYMBOL_EDIT, "Hour", "00", dt_clicked, (void *)(intptr_t)0);
    ui_list_add(&s_dt_list, LV_SYMBOL_EDIT, "Minute", "00", dt_clicked, (void *)(intptr_t)1);
    ui_list_add(&s_dt_list, LV_SYMBOL_EDIT, "Day", "01", dt_clicked, (void *)(intptr_t)2);
    ui_list_add(&s_dt_list, LV_SYMBOL_EDIT, "Month", "Jan", dt_clicked, (void *)(intptr_t)3);
    ui_list_add(&s_dt_list, LV_SYMBOL_EDIT, "Year", "2026", dt_clicked, (void *)(intptr_t)4);
    ui_list_add(&s_dt_list, LV_SYMBOL_DOWNLOAD, "Sync from Internet", net_connected() ? "Wi-Fi ready" : "Wi-Fi required",
                dt_clicked, (void *)(intptr_t)5);
    ui_list_add(&s_dt_list, LV_SYMBOL_SAVE, "Save", "Write to clock", dt_clicked, (void *)(intptr_t)6);

    dt_update_labels();
    ui_list_select(&s_dt_list, 0, false);

    os_set_input(dt_rot, dt_next);
    os_show(scr);
}

/* --- location picker ------------------------------------------------- */
static void loc_confirm(void)
{
    int idx = ui_list_selected(&s_loc_list);
    if (idx >= 0 && idx < WEATHER_LOC_COUNT) {
        settings()->weather_loc = idx;
        settings_save();
        if (net_connected()) weather_refresh_async();
    }
    os_open(&app_settings);
}

static void loc_rot(int delta)
{
    ui_list_rotate(&s_loc_list, delta);
}

static void loc_clicked(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    ui_list_select(&s_loc_list, idx, false);
    loc_confirm();
}

static void locations_enter(void)
{
    lv_obj_t *scr = ui_screen("Weather location", true);
    lv_obj_t *c = ui_content(scr);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

    ui_list_create(&s_loc_list, c, 50, 7);
    for (int i = 0; i < WEATHER_LOC_COUNT; i++) {
        ui_list_add(&s_loc_list, LV_SYMBOL_TINT, WEATHER_LOCATIONS[i].name, NULL,
                    loc_clicked, (void *)(intptr_t)i);
    }
    int idx = settings()->weather_loc;
    if (idx < 0 || idx >= WEATHER_LOC_COUNT) idx = 0;
    ui_list_select(&s_loc_list, idx, false);

    os_set_input(loc_rot, loc_confirm);
    os_show(scr);
}

/* --- settings list --------------------------------------------------- */
static void settings_rot(int delta)
{
    ui_list_rotate(&s_list, delta);
}

static void settings_confirm(void);

static void settings_clicked(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    ui_list_select(&s_list, idx, false);
    settings_confirm();
}

static void settings_confirm(void)
{
    switch (ui_list_selected(&s_list)) {
    case ROW_WIFI:            os_open(&app_wifi); return;
    case ROW_BT:              bt_enter(); return;
    case ROW_DATETIME:        dt_enter(); return;
    case ROW_WEATHER:         locations_enter(); return;
    case ROW_TZ:              cycle_tz(); break;
    case ROW_BRIGHT:          cycle_brightness(); break;
    case ROW_SLEEP:           cycle_sleep(); break;
    case ROW_HAPTIC:          toggle_haptic(); break;
    case ROW_HAPTIC_LEVEL:    cycle_haptic_level(); break;
    case ROW_SHUTTER:         toggle_shutter(); break;
    case ROW_AUDIO:           audio_enter(); return;
    case ROW_INPUT_TEST:      touch_test_enter(); return;
    case ROW_ABOUT:
        ui_message("woci/woci os 0.1",
                   "ESP32-S3R8 - 240x296\nCrowPanel 2.01 inch\n\nDev by: Martin Mocnik");
        return;
    default: return;
    }
    refresh_subs();
}

static void settings_enter(void)
{
    lv_obj_t *scr = ui_screen("Settings", true);
    lv_obj_t *c = ui_content(scr);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

    ui_list_create(&s_list, c, 50, 5);
    ui_list_add(&s_list, LV_SYMBOL_WIFI, "Wi-Fi", "Not connected", settings_clicked, (void *)(intptr_t)ROW_WIFI);
    ui_list_add(&s_list, LV_SYMBOL_BLUETOOTH, "Bluetooth", "Search: woci watch", settings_clicked, (void *)(intptr_t)ROW_BT);
    ui_list_add(&s_list, LV_SYMBOL_HOME, "Date & time", "Manual / internet", settings_clicked, (void *)(intptr_t)ROW_DATETIME);
    ui_list_add(&s_list, LV_SYMBOL_TINT, "Weather location", "Koper, Slovenia", settings_clicked, (void *)(intptr_t)ROW_WEATHER);
    ui_list_add(&s_list, LV_SYMBOL_GPS, "Time zone", "Ljubljana", settings_clicked, (void *)(intptr_t)ROW_TZ);
    ui_list_add(&s_list, LV_SYMBOL_EYE_OPEN, "Brightness", "80%", settings_clicked, (void *)(intptr_t)ROW_BRIGHT);
    ui_list_add(&s_list, LV_SYMBOL_POWER, "Sleep timeout", "2 min", settings_clicked, (void *)(intptr_t)ROW_SLEEP);
    ui_list_add(&s_list, LV_SYMBOL_BELL, "Vibration", "On", settings_clicked, (void *)(intptr_t)ROW_HAPTIC);
    ui_list_add(&s_list, LV_SYMBOL_BELL, "Vibration strength", "3 / 5", settings_clicked, (void *)(intptr_t)ROW_HAPTIC_LEVEL);
    ui_list_add(&s_list, LV_SYMBOL_VIDEO, "Camera shutter key", "Volume Up", settings_clicked, (void *)(intptr_t)ROW_SHUTTER);
    ui_list_add(&s_list, LV_SYMBOL_AUDIO, "Audio test", "Speaker & microphone", settings_clicked, (void *)(intptr_t)ROW_AUDIO);
    ui_list_add(&s_list, LV_SYMBOL_EDIT, "Touch test", "Show tap coordinates", settings_clicked, (void *)(intptr_t)ROW_INPUT_TEST);
    ui_list_add(&s_list, LV_SYMBOL_LIST, "About", "Dev: Martin Mocnik", settings_clicked, (void *)(intptr_t)ROW_ABOUT);

    refresh_subs();
    ui_list_select(&s_list, 0, false);

    os_set_input(settings_rot, settings_confirm);
    os_show(scr);
}

const app_t app_settings = {
    .name = "Settings",
    .enter = settings_enter,
};
