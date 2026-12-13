#include "app.h"

#include <stdio.h>
#include <time.h>

#include "audio.h"
#include "clock.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "haptic.h"
#include "os.h"
#include "ui.h"

static const char *TAG = "clockapp";

/* --- Shared alarm / timer state -------------------------------------- */
static int s_timer_min = 5;
static int64_t s_timer_deadline;      /* 0 = stopped */
static int s_alarm_hour = 7;
static int s_alarm_min = 0;
static bool s_alarm_on;
static bool s_alarm_seen_first;
static int s_alarm_last_key = -1;
static int64_t s_last_poll;

/* --- UI -------------------------------------------------------------- */
static lv_obj_t *s_scr;
static ui_list_t s_list;
static lv_timer_t *s_ui_timer;

enum {
    ROW_TIMER = 0,
    ROW_TIMER_TOGGLE,
    ROW_ALARM_HOUR,
    ROW_ALARM_MIN,
    ROW_ALARM_TOGGLE,
};

static int timer_left_sec(void)
{
    if (!s_timer_deadline) return 0;
    int64_t now = esp_timer_get_time();
    if (now >= s_timer_deadline) return 0;
    return (int)((s_timer_deadline - now) / 1000000);
}

static bool timer_running(void)
{
    return s_timer_deadline != 0 && esp_timer_get_time() < s_timer_deadline;
}

static void ui_refresh(void)
{
    if (!s_scr) return;

    char buf[48];
    int left = timer_left_sec();
    if (timer_running()) {
        snprintf(buf, sizeof(buf), "%d:%02d left", left / 60, left % 60);
        ui_list_update_sub(&s_list, ROW_TIMER, buf);
        lv_label_set_text(ui_row_title(s_list.rows[ROW_TIMER_TOGGLE]), "Stop timer");
    } else {
        snprintf(buf, sizeof(buf), "%d min - tap +5", s_timer_min);
        ui_list_update_sub(&s_list, ROW_TIMER, buf);
        lv_label_set_text(ui_row_title(s_list.rows[ROW_TIMER_TOGGLE]), "Start timer");
    }

    snprintf(buf, sizeof(buf), "%02d", s_alarm_hour);
    ui_list_update_sub(&s_list, ROW_ALARM_HOUR, buf);

    snprintf(buf, sizeof(buf), "%02d", s_alarm_min);
    ui_list_update_sub(&s_list, ROW_ALARM_MIN, buf);

    ui_list_update_sub(&s_list, ROW_ALARM_TOGGLE, s_alarm_on ? "On" : "Off");
}

static void clock_worker(void *arg)
{
    const char *what = (const char *)arg;
    ESP_LOGI(TAG, "%s fired", what);
    haptic_buzz(700);
    audio_speaker_test();
    vTaskDelay(pdMS_TO_TICKS(350));
    audio_speaker_test();
    vTaskDelete(NULL);
}

static void notify(const char *what)
{
    xTaskCreate(clock_worker, "clock_alert", 4096, (void *)what, 4, NULL);
    ui_message(what, "Time is up - tap OK");
}

void clock_poll(void)
{
    int64_t now_us = esp_timer_get_time();

    /* Timer finished while the app was closed or in the background. */
    if (s_timer_deadline && now_us >= s_timer_deadline) {
        s_timer_deadline = 0;
        notify("Timer");
        ui_refresh();
    }

    if (now_us - s_last_poll < 1000000) return;
    s_last_poll = now_us;

    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);

    int key = lt.tm_yday * 10000 + lt.tm_hour * 100 + lt.tm_min;
    if (!s_alarm_seen_first) {
        s_alarm_seen_first = true;
        s_alarm_last_key = key;
    } else if (s_alarm_on && lt.tm_hour == s_alarm_hour &&
               lt.tm_min == s_alarm_min && key != s_alarm_last_key) {
        s_alarm_last_key = key;
        notify("Alarm");
    }

    ui_refresh();
}

/* --- UI actions ------------------------------------------------------ */
static void timer_clicked(lv_event_t *e)
{
    (void)e;
    if (timer_running()) {
        ui_toast("Timer is running");
        return;
    }
    s_timer_min += 5;
    if (s_timer_min > 60) s_timer_min = 5;
    ui_refresh();
}

static void timer_toggle(lv_event_t *e)
{
    (void)e;
    if (timer_running()) {
        s_timer_deadline = 0;
        ui_toast("Timer stopped");
    } else {
        s_timer_deadline = esp_timer_get_time() + (int64_t)s_timer_min * 60 * 1000000LL;
        haptic_tick();
        ui_toast("Timer started");
    }
    ui_refresh();
}

static void alarm_hour_clicked(lv_event_t *e)
{
    (void)e;
    s_alarm_hour = (s_alarm_hour + 1) % 24;
    ui_refresh();
}

static void alarm_min_clicked(lv_event_t *e)
{
    (void)e;
    s_alarm_min = (s_alarm_min + 5) % 60;
    ui_refresh();
}

static void alarm_toggle(lv_event_t *e)
{
    (void)e;
    s_alarm_on = !s_alarm_on;
    haptic_tick();
    ui_refresh();
}

static void clock_rot(int delta)
{
    ui_list_rotate(&s_list, delta);
}

static void clock_confirm(void)
{
    switch (ui_list_selected(&s_list)) {
    case ROW_TIMER:        timer_clicked(NULL); break;
    case ROW_TIMER_TOGGLE: timer_toggle(NULL); break;
    case ROW_ALARM_HOUR:   alarm_hour_clicked(NULL); break;
    case ROW_ALARM_MIN:    alarm_min_clicked(NULL); break;
    case ROW_ALARM_TOGGLE: alarm_toggle(NULL); break;
    default: break;
    }
}

static void clock_deleted(lv_event_t *e)
{
    (void)e;
    if (s_ui_timer) {
        lv_timer_del(s_ui_timer);
        s_ui_timer = NULL;
    }
    s_scr = NULL;
}

static void ui_timer_cb(lv_timer_t *t)
{
    (void)t;
    ui_refresh();
}

static void clock_enter(void)
{
    s_scr = ui_screen("Alarm & Timer", true);
    lv_obj_t *c = ui_content(s_scr);
    lv_obj_add_event_cb(s_scr, clock_deleted, LV_EVENT_DELETE, NULL);

    lv_obj_set_style_pad_all(c, 8, 0);
    lv_obj_set_style_pad_row(c, 6, 0);

    ui_list_create(&s_list, c, 38, 4);

    ui_list_add(&s_list, LV_SYMBOL_PLAY, "Timer", "", timer_clicked, NULL);
    ui_list_add(&s_list, LV_SYMBOL_PAUSE, "Start timer", "", timer_toggle, NULL);
    ui_list_add(&s_list, LV_SYMBOL_UP, "Alarm hour", "07", alarm_hour_clicked, NULL);
    ui_list_add(&s_list, LV_SYMBOL_DOWN, "Alarm minute", "00", alarm_min_clicked, NULL);
    ui_list_add(&s_list, LV_SYMBOL_BELL, "Alarm", "Off", alarm_toggle, NULL);

    ui_list_select(&s_list, 0, false);
    os_set_input(clock_rot, clock_confirm);
    os_show(s_scr);

    ui_refresh();
    s_ui_timer = lv_timer_create(ui_timer_cb, 1000, NULL);
    ESP_LOGI(TAG, "clock screen ready");
}

const app_t app_clock = {
    .name = "Alarm & Timer",
    .enter = clock_enter,
};
