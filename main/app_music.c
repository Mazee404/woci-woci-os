#include "app.h"

#include "ble_hid.h"
#include "os.h"
#include "ui.h"

static lv_obj_t *s_status;
static lv_timer_t *s_timer;

static void act_media(media_key_t key)
{
    if (!ble_hid_connected()) {
        ui_toast("Pair 'woci watch' in Bluetooth settings");
        return;
    }
    ble_hid_media(key);
}

static void prev_cb(lv_event_t *e) { (void)e; act_media(MEDIA_PREV); }
static void next_cb(lv_event_t *e) { (void)e; act_media(MEDIA_NEXT); }
static void play_cb(lv_event_t *e) { (void)e; act_media(MEDIA_PLAY_PAUSE); }
static void vol_up_cb(lv_event_t *e) { (void)e; act_media(MEDIA_VOL_UP); }
static void vol_dn_cb(lv_event_t *e) { (void)e; act_media(MEDIA_VOL_DOWN); }

static void music_rot(int delta)
{
    if (delta > 0) act_media(MEDIA_NEXT);
    else if (delta < 0) act_media(MEDIA_PREV);
}

static void music_confirm(void)
{
    act_media(MEDIA_PLAY_PAUSE);
}

static void music_tick(lv_timer_t *t)
{
    (void)t;
    if (!s_status) return;
    bool on = ble_hid_connected();
    lv_label_set_text(s_status, on ? "Bluetooth connected"
                                   : "Bluetooth: not connected");
    lv_obj_set_style_text_color(s_status, ui_col(on ? UI_OK : UI_MUTED), 0);
}

static void music_deleted(lv_event_t *e)
{
    (void)e;
    if (s_timer) {
        lv_timer_del(s_timer);
        s_timer = NULL;
    }
}

static lv_obj_t *round_button(lv_obj_t *parent, const char *symbol, int size,
                              uint32_t bg, uint32_t fg, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, size, size);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(b, ui_col(bg), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);

    lv_obj_t *l = ui_label(b, symbol, size >= 80 ? &lv_font_montserrat_28
                                                 : &lv_font_montserrat_20, fg);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    return b;
}

static void music_enter(void)
{
    lv_obj_t *scr = ui_screen("Music", true);
    lv_obj_t *c = ui_content(scr);
    lv_obj_add_event_cb(scr, music_deleted, LV_EVENT_DELETE, NULL);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(c, 6, 0);

    s_status = ui_label(c, "Bluetooth: not connected", &lv_font_montserrat_14, UI_MUTED);
    lv_obj_set_width(s_status, LV_PCT(100));
    lv_obj_set_style_text_align(s_status, LV_TEXT_ALIGN_CENTER, 0);

    lv_obj_t *transport = lv_obj_create(c);
    lv_obj_remove_style_all(transport);
    lv_obj_set_size(transport, LV_PCT(100), 96);
    lv_obj_set_flex_flow(transport, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(transport, LV_FLEX_ALIGN_SPACE_EVENLY,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(transport, LV_OBJ_FLAG_SCROLLABLE);

    round_button(transport, LV_SYMBOL_PREV, 62, UI_SURFACE2, UI_TEXT, prev_cb);
    round_button(transport, LV_SYMBOL_PLAY, 84, UI_ACCENT, UI_BG, play_cb);
    round_button(transport, LV_SYMBOL_NEXT, 62, UI_SURFACE2, UI_TEXT, next_cb);

    lv_obj_t *vol = lv_obj_create(c);
    lv_obj_remove_style_all(vol);
    lv_obj_set_size(vol, LV_PCT(100), 46);
    lv_obj_set_flex_flow(vol, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(vol, LV_FLEX_ALIGN_SPACE_EVENLY,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(vol, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_column(vol, 12, 0);

    lv_obj_t *vd = round_button(vol, LV_SYMBOL_VOLUME_MID, 46, UI_SURFACE, UI_TEXT, vol_dn_cb);
    lv_obj_set_style_radius(vd, 12, 0);
    lv_obj_set_width(vd, 100);
    lv_obj_t *vu = round_button(vol, LV_SYMBOL_VOLUME_MAX, 46, UI_SURFACE, UI_TEXT, vol_up_cb);
    lv_obj_set_style_radius(vu, 12, 0);
    lv_obj_set_width(vu, 100);

    lv_obj_t *hint = ui_label(c,
        "Media controls use BLE HID.\nNo track metadata is available.",
        &lv_font_montserrat_14, UI_MUTED);
    lv_obj_set_width(hint, LV_PCT(100));
    lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);

    os_set_input(music_rot, music_confirm);
    os_show(scr);
    music_tick(NULL);
    s_timer = lv_timer_create(music_tick, 700, NULL);
}

const app_t app_music = {
    .name = "Music",
    .enter = music_enter,
};
