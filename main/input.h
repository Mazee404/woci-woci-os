#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"

typedef enum {
    INPUT_ROTATE = 0,
    INPUT_CONFIRM,
    INPUT_BACK,
} input_type_t;

typedef struct {
    input_type_t type;
    int delta;          /* for INPUT_ROTATE: positive = clockwise/down */
} input_event_t;

esp_err_t input_init(void);
bool input_poll(input_event_t *ev, TickType_t ticks);

/* Used by the touch task when a right-to-left swipe is detected. */
void input_post_back(void);
