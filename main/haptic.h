#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/* Vibration motor on GPIO45, driven with PWM so the strength can change. */
esp_err_t haptic_init(void);

/* Short feedback pulse used while scrolling menus. */
void haptic_tick(void);

/* Longer pulse used by the "Vibration test" entry in Settings. */
void haptic_buzz(uint32_t ms);

/* Called when the user changes the settings. */
void haptic_apply(void);
