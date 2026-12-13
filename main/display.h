#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "lvgl.h"

/* Creates the GC9309 panel and the LVGL display attached to it. */
esp_err_t display_init(void);

lv_display_t *display_lvgl(void);
void display_set_backlight(int percent);
