#include "app.h"

#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net.h"
#include "os.h"
#include "ui.h"
#include "weather.h"

static const char *TAG = "wifi_app";

#define MAX_APS 20

static wifi_ap_record_t s_aps[MAX_APS];
static int s_ap_count;
static volatile bool s_scanning;
static volatile bool s_scan_failed;
static volatile int s_connect_result; /* -1 pending, 0 fail, 1 ok */

static lv_obj_t *s_scr;       /* Wi-Fi list screen */
static lv_obj_t *s_flow_scr;  /* current screen of the Wi-Fi flow */
static lv_obj_t *s_content;
static lv_obj_t *s_status;
static lv_timer_t *s_timer;
static ui_list_t s_list;

static char s_ssid[40];
static char s_conn_ssid[40];
static char s_conn_pass[64];

void wifi_start_connect(const char *ssid, const char *pass);
static void connect_selected(int idx);
static void rebuild_rows(void);

static void wifi_deleted(lv_event_t *e)
{
    lv_obj_t *target = lv_event_get_target(e);
    if (s_scr == target) {
        s_scr = NULL;
        s_content = NULL;
        if (s_timer) {
            lv_timer_del(s_timer);
            s_timer = NULL;
        }
    }
    if (s_flow_scr == target) s_flow_scr = NULL;
}

static void status_tick(lv_timer_t *t)
{
    (void)t;
    if (!s_status) return;
    if (net_connected()) {
        static char buf[64];
        snprintf(buf, sizeof(buf), "Connected - %s", net_ip());
        lv_label_set_text(s_status, buf);
        lv_obj_set_style_text_color(s_status, ui_col(UI_OK), 0);
    } else if (s_scanning) {
        lv_label_set_text(s_status, "Scanning...");
        lv_obj_set_style_text_color(s_status, ui_col(UI_ACCENT2), 0);
    } else if (s_ap_count > 0) {
        static char buf[64];
        snprintf(buf, sizeof(buf), "Not connected - %d networks", s_ap_count);
        lv_label_set_text(s_status, buf);
        lv_obj_set_style_text_color(s_status, ui_col(UI_MUTED), 0);
    } else {
        lv_label_set_text(s_status, "Not connected");
        lv_obj_set_style_text_color(s_status, ui_col(UI_MUTED), 0);
    }
}

static void row_clicked(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    ui_list_select(&s_list, idx, false);
    connect_selected(idx);
}

static void scan_applied(void *arg)
{
    (void)arg;
    if (!s_scr || lv_screen_active() != s_scr) return;
    rebuild_rows();
}

static void scan_task(void *arg)
{
    (void)arg;
    int n = net_scan(s_aps, MAX_APS);
    s_ap_count = n < 0 ? 0 : n;
    s_scan_failed = n < 0;
    s_scanning = false;
    lv_async_call(scan_applied, NULL);
    ESP_LOGI(TAG, "scan found %d networks (result %d)", s_ap_count, n);
    vTaskDelete(NULL);
}

static void start_scan(void)
{
    if (s_scanning || !net_started()) return;
    s_scanning = true;
    s_scan_failed = false;
    ui_toast("Scanning Wi-Fi...");
    if (xTaskCreate(scan_task, "wifi_scan", 4096, NULL, 4, NULL) != pdPASS) {
        s_scanning = false;
    }
}

static void rebuild_rows(void)
{
    if (!s_content) return;

    if (s_list.box) lv_obj_del(s_list.box);
    ui_list_create(&s_list, s_content, 48, 7);

    if (s_ap_count <= 0) {
        if (s_scan_failed) {
            ui_list_add(&s_list, LV_SYMBOL_WARNING, "Scan failed", "Tap Scan to retry", NULL, NULL);
        } else {
            ui_list_add(&s_list, LV_SYMBOL_WARNING, "No networks found", "Tap Scan to retry", NULL, NULL);
        }
        return;
    }

    static char sub[MAX_APS][32];
    for (int i = 0; i < s_ap_count; i++) {
        const char *name = (const char *)s_aps[i].ssid;
        if (!name[0]) name = "Hidden network";
        snprintf(sub[i], sizeof(sub[i]), "%s - %d dBm",
                 s_aps[i].authmode == WIFI_AUTH_OPEN ? "Open" : "Secured",
                 s_aps[i].rssi);
        ui_list_add(&s_list, LV_SYMBOL_WIFI, name, sub[i],
                    row_clicked, (void *)(intptr_t)i);
    }
    ui_list_select(&s_list, 0, false);
}

/* --- password screen ------------------------------------------------ */
static void password_connect_cb(lv_event_t *e)
{
    lv_obj_t *ta = (lv_obj_t *)lv_event_get_user_data(e);
    wifi_start_connect(s_ssid, ta ? lv_textarea_get_text(ta) : "");
}

static void password_enter(const char *ssid)
{
    snprintf(s_ssid, sizeof(s_ssid), "%s", ssid);

    lv_obj_t *scr = ui_screen(ssid, true);
    lv_obj_add_event_cb(scr, wifi_deleted, LV_EVENT_DELETE, NULL);
    s_flow_scr = scr;

    lv_obj_t *c = ui_content(scr);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(c, 4, 0);
    lv_obj_set_style_pad_row(c, 5, 0);

    lv_obj_t *ta = lv_textarea_create(c);
    lv_obj_set_size(ta, LV_PCT(100), 36);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_password_mode(ta, true);
    lv_textarea_set_placeholder_text(ta, "Wi-Fi password");
    lv_obj_set_style_text_font(ta, &lv_font_montserrat_14, 0);

    lv_obj_t *kb = lv_keyboard_create(c);
    lv_obj_set_size(kb, LV_PCT(100), 140);
    lv_keyboard_set_textarea(kb, ta);
    lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_TEXT_LOWER);
    /* The keyboard check mark starts the connection too. */
    lv_obj_add_event_cb(kb, password_connect_cb, LV_EVENT_READY, ta);

    lv_obj_t *btn = ui_button(c, "Connect", UI_ACCENT, UI_BG, password_connect_cb, ta);
    lv_obj_set_size(btn, 150, 30);
    lv_obj_set_style_text_font(btn, &lv_font_montserrat_14, 0);

    os_set_input(NULL, NULL);
    os_show(scr);
}

/* --- connect task ---------------------------------------------------- */
static void connect_done(void *arg)
{
    (void)arg;
    if (!s_flow_scr) return; /* user left the Wi-Fi flow */
    if (s_connect_result == 1) {
        ui_toast("Wi-Fi connected");
        weather_refresh_async();
    } else {
        ui_toast("Connection failed");
    }
    app_wifi.enter();
}

static void connect_task(void *arg)
{
    (void)arg;
    bool ok = net_connect(s_conn_ssid, s_conn_pass, 12000);
    if (ok) {
        net_save_credentials(s_conn_ssid, s_conn_pass);
        ESP_LOGI(TAG, "connected to %s", s_conn_ssid);
    } else {
        ESP_LOGW(TAG, "failed to connect to %s", s_conn_ssid);
    }
    s_connect_result = ok ? 1 : 0;
    lv_async_call(connect_done, NULL);

    if (ok) net_sync_time(8000);
    vTaskDelete(NULL);
}

void wifi_start_connect(const char *ssid, const char *pass)
{
    snprintf(s_conn_ssid, sizeof(s_conn_ssid), "%s", ssid);
    snprintf(s_conn_pass, sizeof(s_conn_pass), "%s", pass ? pass : "");
    s_connect_result = -1;
    ui_toast("Connecting...");
    if (xTaskCreate(connect_task, "wifi_conn", 4096, NULL, 4, NULL) != pdPASS) {
        ui_toast("Out of memory");
    }
}

static void connect_selected(int idx)
{
    if (idx < 0 || idx >= s_ap_count) return;
    const char *ssid = (const char *)s_aps[idx].ssid;
    if (!ssid[0]) return;
    if (s_aps[idx].authmode == WIFI_AUTH_OPEN) {
        wifi_start_connect(ssid, "");
    } else {
        password_enter(ssid);
    }
}

static void forget_cb(lv_event_t *e)
{
    (void)e;
    net_forget();
    net_disconnect();
    ui_toast("Saved Wi-Fi forgotten");
    status_tick(NULL);
}

static void scan_cb(lv_event_t *e)
{
    (void)e;
    start_scan();
}

static void wifi_confirm(void)
{
    connect_selected(ui_list_selected(&s_list));
}

static void wifi_rot(int delta)
{
    ui_list_rotate(&s_list, delta);
}

static void wifi_enter(void)
{
    s_scr = ui_screen("Wi-Fi", true);
    s_flow_scr = s_scr;
    s_content = ui_content(s_scr);
    lv_obj_add_event_cb(s_scr, wifi_deleted, LV_EVENT_DELETE, NULL);
    lv_obj_set_flex_align(s_content, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(s_content, 6, 0);

    s_status = ui_label(s_content, "Not connected", &lv_font_montserrat_14, UI_MUTED);
    lv_obj_set_width(s_status, LV_PCT(100));

    ui_list_create(&s_list, s_content, 48, 7);
    ui_list_add(&s_list, LV_SYMBOL_WIFI, "Scan for networks", "Tap Scan below", NULL, NULL);

    lv_obj_t *bar = lv_obj_create(s_content);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, LV_PCT(100), 42);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_SPACE_EVENLY,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *scan = ui_button(bar, "Scan", UI_SURFACE2, UI_TEXT, scan_cb, NULL);
    lv_obj_set_size(scan, 100, 40);
    lv_obj_t *forget = ui_button(bar, "Forget", UI_SURFACE2, UI_DANGER, forget_cb, NULL);
    lv_obj_set_size(forget, 100, 40);

    os_set_input(wifi_rot, wifi_confirm);
    os_show(s_scr);

    status_tick(NULL);
    s_timer = lv_timer_create(status_tick, 1000, NULL);

    if (s_ap_count > 0) rebuild_rows();
    start_scan();
}

const app_t app_wifi = {
    .name = "Wi-Fi",
    .enter = wifi_enter,
};
