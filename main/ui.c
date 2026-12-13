#include "ui.h"

#include <stdio.h>
#include <string.h>
#include "board.h"
#include "display.h"
#include "esp_log.h"
#include "haptic.h"

static const char *TAG = "ui";
static lv_obj_t *s_current;
static lv_obj_t *s_modal;

lv_color_t ui_col(uint32_t hex)
{
    return lv_color_hex(hex);
}

lv_obj_t *ui_content(lv_obj_t *scr)
{
    return scr ? (lv_obj_t *)lv_obj_get_user_data(scr) : NULL;
}

static void back_clicked(lv_event_t *e)
{
    (void)e;
    haptic_tick();
    extern void os_go_home(void);
    os_go_home();
}

/* Every tappable row gives the same short pulse as the encoder. */
static void row_tapped(lv_event_t *e)
{
    (void)e;
    haptic_tick();
}

lv_obj_t *ui_screen(const char *title, bool back)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_remove_style_all(scr);
    lv_obj_set_size(scr, WOCI_LCD_H_RES, WOCI_LCD_V_RES);
    lv_obj_set_style_bg_color(scr, ui_col(UI_BG), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(scr, LV_SCROLLBAR_MODE_OFF);

    int top = 0;
    if (title) {
        top = 34;
        lv_obj_t *bar = lv_obj_create(scr);
        lv_obj_remove_style_all(bar);
        lv_obj_set_size(bar, WOCI_LCD_H_RES, top);
        lv_obj_set_pos(bar, 0, 0);
        lv_obj_set_style_bg_color(bar, ui_col(UI_SURFACE), 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *lab = lv_label_create(bar);
        lv_label_set_text(lab, title);
        lv_obj_set_style_text_color(lab, ui_col(UI_TEXT), 0);
        lv_obj_set_style_text_font(lab, &lv_font_montserrat_20, 0);
        lv_obj_align(lab, LV_ALIGN_CENTER, 0, 0);
    }

    /* Matching bar at the bottom with a centred Back action. */
    int bottom = back ? 34 : 0;
    if (back) {
        lv_obj_t *bbar = lv_obj_create(scr);
        lv_obj_remove_style_all(bbar);
        lv_obj_set_size(bbar, WOCI_LCD_H_RES, bottom);
        lv_obj_set_pos(bbar, 0, WOCI_LCD_V_RES - bottom);
        lv_obj_set_style_bg_color(bbar, ui_col(UI_SURFACE), 0);
        lv_obj_set_style_bg_opa(bbar, LV_OPA_COVER, 0);
        lv_obj_clear_flag(bbar, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *b = lv_button_create(bbar);
        lv_obj_remove_style_all(b);
        lv_obj_set_size(b, WOCI_LCD_H_RES, bottom);
        lv_obj_center(b);
        lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
        lv_obj_add_event_cb(b, back_clicked, LV_EVENT_CLICKED, NULL);

        lv_obj_t *bl = lv_label_create(b);
        lv_label_set_text(bl, "Back");
        lv_obj_set_style_text_color(bl, ui_col(UI_ACCENT), 0);
        lv_obj_set_style_text_font(bl, &lv_font_montserrat_20, 0);
        lv_obj_center(bl);
    }

    lv_obj_t *content = lv_obj_create(scr);
    lv_obj_remove_style_all(content);
    lv_obj_set_size(content, WOCI_LCD_H_RES, WOCI_LCD_V_RES - top - bottom);
    lv_obj_set_pos(content, 0, top);
    lv_obj_set_style_pad_all(content, 10, 0);
    lv_obj_set_style_bg_opa(content, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(content, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(content, 8, 0);
    lv_obj_clear_flag(content, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(content, LV_SCROLLBAR_MODE_OFF);

    lv_obj_set_user_data(scr, content);
    s_current = scr;
    return scr;
}

lv_obj_t *ui_label(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font ? font : &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(l, ui_col(color), 0);
    return l;
}

lv_obj_t *ui_button(lv_obj_t *parent, const char *text, uint32_t bg, uint32_t fg,
                    lv_event_cb_t cb, void *user)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_height(b, 46);
    lv_obj_set_width(b, LV_PCT(100));
    lv_obj_set_style_bg_color(b, ui_col(bg), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(b, 12, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);

    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_color(l, ui_col(fg), 0);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_20, 0);
    lv_obj_center(l);

    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
    return b;
}

lv_obj_t *ui_row(lv_obj_t *parent, const char *symbol, const char *title,
                 const char *sub, lv_event_cb_t cb, void *user)
{
    lv_obj_t *r = lv_button_create(parent);
    lv_obj_remove_style_all(r);
    lv_obj_set_width(r, LV_PCT(100));
    lv_obj_set_height(r, 54);
    lv_obj_set_style_bg_color(r, ui_col(UI_SURFACE), 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(r, 14, 0);
    lv_obj_set_style_border_width(r, 0, 0);
    lv_obj_set_style_pad_hor(r, 12, 0);
    lv_obj_set_style_pad_ver(r, 4, 0);
    lv_obj_set_style_shadow_width(r, 0, 0);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, 10, 0);

    if (symbol) {
        lv_obj_t *i = lv_label_create(r);
        lv_label_set_text(i, symbol);
        lv_obj_set_style_text_color(i, ui_col(UI_ACCENT), 0);
        lv_obj_set_style_text_font(i, &lv_font_montserrat_20, 0);
        lv_obj_set_width(i, 24);
    }

    lv_obj_t *box = lv_obj_create(r);
    lv_obj_remove_style_all(box);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_CLICKABLE); /* let the whole row take the tap */
    lv_obj_set_flex_grow(box, 1);
    lv_obj_set_height(box, LV_PCT(100));
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    /* Keep the title vertically centred when there is no subtitle. */
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER,
                          (sub && sub[0]) ? LV_FLEX_ALIGN_START : LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_START);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_row(box, 0, 0);

    lv_obj_t *t = lv_label_create(box);
    lv_label_set_text(t, title);
    lv_obj_set_style_text_color(t, ui_col(UI_TEXT), 0);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_20, 0);
    lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
    lv_obj_set_width(t, LV_PCT(100));

    if (sub && sub[0]) {
        lv_obj_t *s = lv_label_create(box);
        lv_label_set_text(s, sub);
        lv_obj_set_style_text_color(s, ui_col(UI_MUTED), 0);
        lv_obj_set_style_text_font(s, &lv_font_montserrat_14, 0);
        lv_label_set_long_mode(s, LV_LABEL_LONG_DOT);
        lv_obj_set_width(s, LV_PCT(100));
    }

    lv_obj_t *c = lv_label_create(r);
    lv_label_set_text(c, LV_SYMBOL_RIGHT);
    lv_obj_set_style_text_color(c, ui_col(UI_MUTED), 0);
    lv_obj_set_style_text_font(c, &lv_font_montserrat_14, 0);

    if (cb) lv_obj_add_event_cb(r, cb, LV_EVENT_CLICKED, user);
    if (cb) lv_obj_add_event_cb(r, row_tapped, LV_EVENT_CLICKED, NULL);
    return r;
}

lv_obj_t *ui_row_subtitle(lv_obj_t *row)
{
    if (!row) return NULL;
    if (lv_obj_get_child_count(row) < 2) return NULL;
    lv_obj_t *box = lv_obj_get_child(row, 1); /* symbol, box, arrow */
    if (!box) return NULL;
    if (lv_obj_get_child_count(box) >= 2) return lv_obj_get_child(box, 1);
    return NULL;
}

lv_obj_t *ui_row_title(lv_obj_t *row)
{
    if (!row) return NULL;
    if (lv_obj_get_child_count(row) < 2) return NULL;
    lv_obj_t *box = lv_obj_get_child(row, 1);
    if (!box) return NULL;
    if (lv_obj_get_child_count(box) >= 1) return lv_obj_get_child(box, 0);
    return NULL;
}

static void list_apply_sel(ui_list_t *l)
{
    for (int i = 0; i < l->count; i++) {
        lv_obj_t *r = l->rows[i];
        bool on = (i == l->sel);
        lv_obj_set_style_bg_color(r, ui_col(on ? UI_SURFACE2 : UI_SURFACE), 0);
        lv_obj_set_style_border_width(r, on ? 2 : 0, 0);
        lv_obj_set_style_border_color(r, ui_col(UI_ACCENT), 0);
    }
}

void ui_list_create(ui_list_t *l, lv_obj_t *parent, int row_h, int gap)
{
    memset(l, 0, sizeof(*l));
    l->row_h = row_h;
    l->gap = gap;
    l->box = lv_obj_create(parent);
    lv_obj_remove_style_all(l->box);
    lv_obj_set_width(l->box, LV_PCT(100));
    lv_obj_set_flex_grow(l->box, 1);
    lv_obj_set_style_bg_opa(l->box, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(l->box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(l->box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(l->box, gap, 0);
    lv_obj_set_style_pad_all(l->box, 0, 0);
    lv_obj_set_scroll_dir(l->box, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(l->box, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_scroll_snap_y(l->box, LV_SCROLL_SNAP_NONE);
    lv_obj_add_flag(l->box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(l->box, LV_OPA_TRANSP, LV_PART_SCROLLBAR);
}

lv_obj_t *ui_list_add(ui_list_t *l, const char *symbol, const char *title,
                      const char *sub, lv_event_cb_t cb, void *user)
{
    if (l->count >= UI_LIST_MAX) return NULL;
    lv_obj_t *r = ui_row(l->box, symbol, title, sub, cb, user);
    lv_obj_set_height(r, l->row_h);
    lv_obj_set_style_pad_ver(r, (l->row_h >= 54) ? 4 : 2, 0);
    l->rows[l->count] = r;
    l->count++;
    if (l->count == 1) l->sel = 0;
    list_apply_sel(l);
    return r;
}

void ui_list_rotate(ui_list_t *l, int delta)
{
    if (l->count <= 0 || delta == 0) return;
    int step = delta > 3 ? 3 : (delta < -3 ? -3 : delta);
    int sel = l->sel + step;
    if (sel < 0) sel = 0;
    if (sel > l->count - 1) sel = l->count - 1;
    if (sel == l->sel) return;
    l->sel = sel;
    list_apply_sel(l);
    lv_obj_scroll_to_view(l->rows[sel], LV_ANIM_ON);
}

void ui_list_select(ui_list_t *l, int sel, bool anim)
{
    if (l->count <= 0) return;
    if (sel < 0) sel = 0;
    if (sel > l->count - 1) sel = l->count - 1;
    l->sel = sel;
    list_apply_sel(l);
    lv_obj_scroll_to_view(l->rows[sel], anim ? LV_ANIM_ON : LV_ANIM_OFF);
}

int ui_list_selected(const ui_list_t *l)
{
    return l->sel;
}

void ui_list_update_sub(ui_list_t *l, int index, const char *sub)
{
    if (index < 0 || index >= l->count) return;
    lv_obj_t *s = ui_row_subtitle(l->rows[index]);
    if (s) lv_label_set_text(s, sub);
}

/* ------------------------------------------------------------------ */
/* Toast / message                                                     */
/* ------------------------------------------------------------------ */
static void toast_del_cb(lv_timer_t *t)
{
    lv_obj_t *o = lv_timer_get_user_data(t);
    if (o) lv_obj_del(o);
    lv_timer_del(t);
}

void ui_toast(const char *text)
{
    lv_obj_t *o = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(o, ui_col(UI_SURFACE2), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, 14, 0);
    lv_obj_set_style_pad_hor(o, 16, 0);
    lv_obj_set_style_pad_ver(o, 10, 0);
    lv_obj_align(o, LV_ALIGN_BOTTOM_MID, 0, -18);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *l = lv_label_create(o);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_color(l, ui_col(UI_TEXT), 0);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_14, 0);
    lv_obj_center(l);

    lv_timer_t *t = lv_timer_create(toast_del_cb, 2200, o);
    lv_timer_set_repeat_count(t, 1);
}

static void msg_close_cb(lv_event_t *e)
{
    (void)e;
    ui_modal_close();
}

bool ui_modal_close(void)
{
    if (!s_modal) return false;
    lv_obj_t *m = s_modal;
    s_modal = NULL;
    /* Deferred: this is often called from the modal's own button event. */
    lv_obj_delete_async(m);
    return true;
}

void ui_message(const char *title, const char *text)
{
    ui_modal_close();

    lv_obj_t *m = lv_obj_create(lv_layer_top());
    s_modal = m;
    lv_obj_remove_style_all(m);
    lv_obj_set_size(m, 216, 180);
    /* Centred on the display, as requested. */
    lv_obj_align(m, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(m, ui_col(UI_SURFACE), 0);
    lv_obj_set_style_bg_opa(m, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(m, 16, 0);
    lv_obj_set_style_border_width(m, 1, 0);
    lv_obj_set_style_border_color(m, ui_col(UI_SURFACE2), 0);
    lv_obj_set_style_pad_all(m, 14, 0);
    lv_obj_clear_flag(m, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *t = ui_label(m, title, &lv_font_montserrat_20, UI_TEXT);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 0);

    lv_obj_t *b = ui_label(m, text, &lv_font_montserrat_14, UI_MUTED);
    lv_obj_set_width(b, LV_PCT(100));
    lv_label_set_long_mode(b, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(b, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 30);

    lv_obj_t *ok = ui_button(m, "OK", UI_ACCENT, UI_BG, msg_close_cb, m);
    lv_obj_set_size(ok, 90, 36);
    lv_obj_align(ok, LV_ALIGN_BOTTOM_MID, 0, 0);
}

void ui_set_current(lv_obj_t *scr)
{
    s_current = scr;
}

lv_obj_t *ui_current(void)
{
    return s_current;
}

void ui_init(void)
{
    lv_theme_t *th = lv_theme_default_init(display_lvgl(),
                                           ui_col(UI_ACCENT),
                                           ui_col(UI_SURFACE2),
                                           true,
                                           &lv_font_montserrat_14);
    lv_display_set_theme(display_lvgl(), th);
    lv_obj_set_style_bg_color(lv_screen_active(), ui_col(UI_BG), 0);
    ESP_LOGI(TAG, "dark theme ready");
}
