#pragma once

#include <stdbool.h>
#include "lvgl.h"

/* woci/woci os dark palette */
#define UI_BG       0x000000
#define UI_SURFACE  0x121820
#define UI_SURFACE2 0x1E2B38
#define UI_ACCENT   0x4AD6C4
#define UI_ACCENT2  0xFFB454
#define UI_TEXT     0xEAF2FA
#define UI_MUTED    0x8A9AAB
#define UI_DANGER   0xFF6B6B
#define UI_OK       0x5BE38B

void ui_init(void);
lv_color_t ui_col(uint32_t hex);

/* Screen with a dark background and optional top bar (title + back arrow). */
lv_obj_t *ui_screen(const char *title, bool back);
lv_obj_t *ui_content(lv_obj_t *scr);
void ui_set_current(lv_obj_t *scr);
lv_obj_t *ui_current(void);

/* Widgets */
lv_obj_t *ui_label(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color);
lv_obj_t *ui_button(lv_obj_t *parent, const char *text, uint32_t bg, uint32_t fg,
                    lv_event_cb_t cb, void *user);
lv_obj_t *ui_row(lv_obj_t *parent, const char *symbol, const char *title,
                 const char *sub, lv_event_cb_t cb, void *user);

/* Encoder friendly selectable list. Rows are also tappable. */
#define UI_LIST_MAX 24
typedef struct ui_list {
    lv_obj_t *box;
    lv_obj_t *rows[UI_LIST_MAX];
    int count;
    int sel;
    int row_h;
    int gap;
} ui_list_t;

void ui_list_create(ui_list_t *l, lv_obj_t *parent, int row_h, int gap);
lv_obj_t *ui_list_add(ui_list_t *l, const char *symbol, const char *title,
                      const char *sub, lv_event_cb_t cb, void *user);
void ui_list_rotate(ui_list_t *l, int delta);
void ui_list_select(ui_list_t *l, int sel, bool anim);
int ui_list_selected(const ui_list_t *l);
void ui_list_update_sub(ui_list_t *l, int index, const char *sub);

/* Refresh helper: find the subtitle label under a row (may return NULL). */
lv_obj_t *ui_row_subtitle(lv_obj_t *row);

/* Refresh helper: find the title label under a row (may return NULL). */
lv_obj_t *ui_row_title(lv_obj_t *row);

/* Non-blocking toast at the bottom of the screen. */
void ui_toast(const char *text);

/* Simple centered message with an OK button. */
void ui_message(const char *title, const char *text);

/* Close the current message if any. Returns true if something was closed. */
bool ui_modal_close(void);
