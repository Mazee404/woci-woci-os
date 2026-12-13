#include "os.h"

#include "board.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "haptic.h"
#include "settings.h"
#include "touch.h"
#include "ui.h"

static const char *TAG = "os";

static lv_obj_t *s_scr;
static const app_t *s_next_app;
static void (*s_rot_cb)(int delta);
static void (*s_confirm_cb)(void);
static int64_t s_last_activity;

void os_show(lv_obj_t *scr)
{
    if (!scr) return;
    lv_obj_t *old = s_scr;
    s_scr = scr;
    ui_set_current(scr);
    lv_screen_load(scr);
    if (old && old != scr) {
        /* Normally the screen was already deleted by os_service(), so this
           is only a safety net for direct os_show() calls. */
        lv_obj_delete_async(old);
    }
}

void os_service(void)
{
    if (!s_next_app) return;

    const app_t *app = s_next_app;
    s_next_app = NULL;

    /* Leave the current screen before the new one is built. Deleting it here
       (outside of LVGL event callbacks) also stops its timer reliably, so an
       app can never end up with two live screens. */
    lv_obj_t *old = s_scr;
    s_scr = NULL;
    ui_set_current(NULL);
    if (old) lv_obj_delete(old);

    touch_flush();
    ESP_LOGI(TAG, "open %s", app->name);
    app->enter();
}

void os_set_input(void (*rotate)(int delta), void (*confirm)(void))
{
    s_rot_cb = rotate;
    s_confirm_cb = confirm;
}

void os_input_rotate(int delta)
{
    if (ui_modal_close()) return;
    if (s_rot_cb) {
        s_rot_cb(delta);
        haptic_tick();
    }
}

void os_input_confirm(void)
{
    if (ui_modal_close()) return;
    haptic_tick();
    if (s_confirm_cb) s_confirm_cb();
}

void os_go_home(void)
{
    if (ui_modal_close()) return;
    haptic_tick();
    s_next_app = &app_home;
}

void os_open(const app_t *app)
{
    if (!app) return;
    s_next_app = app;
}

void os_sleep_now(void)
{
    board_light_sleep();
    /* Drop the tap that woke the watch so it cannot click a menu row. */
    touch_flush();
    s_last_activity = esp_timer_get_time();
    s_next_app = &app_home;
}

void os_note_activity(void)
{
    s_last_activity = esp_timer_get_time();
}

void os_idle_check(void)
{
    settings_t *cfg = settings();
    if (cfg->sleep_sec <= 0) return;

    int64_t now = esp_timer_get_time();
    if (s_last_activity == 0) {
        s_last_activity = now;
        return;
    }
    if (now - s_last_activity > (int64_t)cfg->sleep_sec * 1000000LL) {
        os_sleep_now();
    }
}

static void splash_finished(lv_timer_t *timer)
{
    (void)timer;
    os_open(&app_home);
}

void os_start(void)
{
    ui_init();

    lv_obj_t *splash = lv_obj_create(NULL);
    lv_obj_remove_style_all(splash);
    lv_obj_set_size(splash, WOCI_LCD_H_RES, WOCI_LCD_V_RES);
    lv_obj_set_style_bg_color(splash, ui_col(UI_BG), 0);
    lv_obj_set_style_bg_opa(splash, LV_OPA_COVER, 0);
    lv_obj_clear_flag(splash, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *title = lv_label_create(splash);
    lv_label_set_text(title, "WOCI");
    lv_obj_set_style_text_color(title, ui_col(UI_ACCENT), 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_48, 0);
    lv_obj_align(title, LV_ALIGN_CENTER, 0, -18);

    lv_obj_t *subtitle = lv_label_create(splash);
    lv_label_set_text(subtitle, "WOCI OS 1.0");
    lv_obj_set_style_text_color(subtitle, ui_col(UI_TEXT), 0);
    lv_obj_set_style_text_font(subtitle, &lv_font_montserrat_14, 0);
    lv_obj_align(subtitle, LV_ALIGN_CENTER, 0, 32);

    os_show(splash);
    lv_timer_t *timer = lv_timer_create(splash_finished, 900, NULL);
    lv_timer_set_repeat_count(timer, 1);
    s_last_activity = esp_timer_get_time();
}
