#include "app.h"

#include <stdio.h>

#include "ble_hid.h"
#include "os.h"
#include "settings.h"
#include "ui.h"

static lv_obj_t *s_status;
static lv_obj_t *s_key;
static lv_timer_t *s_timer;

static const char *key_name(void)
{
    return settings()->shutter_key == SHUTTER_ENTER ? "Enter" : "Volume Up";
}

static void key_label_refresh(void)
{
    if (!s_key) return;
    static char buf[48];
    snprintf(buf, sizeof(buf), "Shutter key: %s", key_name());
    lv_label_set_text(s_key, buf);
}

static void shutter(void)
{
    if (!ble_hid_connected()) {
        ui_toast("Pair 'woci watch' in Bluetooth settings");
        return;
    }
    ble_hid_shutter(settings()->shutter_key);
    ui_toast("Shutter sent");
}

static void shutter_cb(lv_event_t *e)
{
    (void)e;
    shutter();
}

static void key_cb(lv_event_t *e)
{
    (void)e;
    settings_t *cfg = settings();
    cfg->shutter_key = (cfg->shutter_key == SHUTTER_ENTER) ? SHUTTER_VOLUME_UP : SHUTTER_ENTER;
    settings_save();
    key_label_refresh();
    ui_toast(cfg->shutter_key == SHUTTER_ENTER ? "Key: Enter" : "Key: Volume Up");
}

static void camera_rot(int delta)
{
    (void)delta;
    settings_t *cfg = settings();
    cfg->shutter_key = (cfg->shutter_key == SHUTTER_ENTER) ? SHUTTER_VOLUME_UP : SHUTTER_ENTER;
    settings_save();
    key_label_refresh();
}

static void camera_confirm(void)
{
    shutter();
}

static void camera_tick(lv_timer_t *t)
{
    (void)t;
    if (!s_status) return;
    bool on = ble_hid_connected();
    lv_label_set_text(s_status, on ? "Bluetooth connected"
                                   : "Bluetooth: not connected");
    lv_obj_set_style_text_color(s_status, ui_col(on ? UI_OK : UI_MUTED), 0);
}

static void camera_deleted(lv_event_t *e)
{
    (void)e;
    if (s_timer) {
        lv_timer_del(s_timer);
        s_timer = NULL;
    }
}

static void camera_enter(void)
{
    lv_obj_t *scr = ui_screen("Remote Camera", true);
    lv_obj_t *c = ui_content(scr);
    lv_obj_add_event_cb(scr, camera_deleted, LV_EVENT_DELETE, NULL);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(c, 6, 0);

    s_status = ui_label(c, "Bluetooth: not connected", &lv_font_montserrat_14, UI_MUTED);
    lv_obj_set_width(s_status, LV_PCT(100));
    lv_obj_set_style_text_align(s_status, LV_TEXT_ALIGN_CENTER, 0);

    lv_obj_t *btn = lv_button_create(c);
    lv_obj_remove_style_all(btn);
    lv_obj_set_size(btn, 128, 128);
    lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(btn, ui_col(UI_SURFACE2), 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(btn, 5, 0);
    lv_obj_set_style_border_color(btn, ui_col(UI_ACCENT2), 0);
    lv_obj_add_event_cb(btn, shutter_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *inner = lv_obj_create(btn);
    lv_obj_remove_style_all(inner);
    lv_obj_set_size(inner, 92, 92);
    lv_obj_center(inner);
    lv_obj_set_style_radius(inner, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(inner, ui_col(UI_TEXT), 0);
    lv_obj_set_style_bg_opa(inner, LV_OPA_COVER, 0);
    lv_obj_clear_flag(inner, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *icon = ui_label(inner, LV_SYMBOL_VIDEO, &lv_font_montserrat_28, UI_BG);
    lv_obj_center(icon);

    s_key = ui_label(c, "Shutter key: Volume Up", &lv_font_montserrat_14, UI_TEXT);
    lv_obj_set_width(s_key, LV_PCT(100));
    lv_obj_set_style_text_align(s_key, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_add_flag(s_key, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_key, key_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *hint = ui_label(c,
        "Open the camera app on your phone,\nthen tap the shutter.",
        &lv_font_montserrat_14, UI_MUTED);
    lv_obj_set_width(hint, LV_PCT(100));
    lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);

    key_label_refresh();
    os_set_input(camera_rot, camera_confirm);
    os_show(scr);
    camera_tick(NULL);
    s_timer = lv_timer_create(camera_tick, 700, NULL);
}

const app_t app_camera = {
    .name = "Remote Camera",
    .enter = camera_enter,
};
