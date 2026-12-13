#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "lvgl.h"

typedef struct {
    bool pressed;
    uint16_t x;
    uint16_t y;
} touch_state_t;

esp_err_t touch_init(void);

/* Copy the latest sampled point (thread safe). */
void touch_get(touch_state_t *out);

/* Pointer indev used by LVGL, so the OS can cancel a synthetic click when a
   right-to-left swipe is turned into a Back action. */
lv_indev_t *touch_indev(void);

/* Forget any pending press (called when switching screens). */
void touch_flush(void);
