#pragma once

#include <stdint.h>
#include <stdbool.h>

#define SETTINGS_MAGIC 0x574F434Bu /* "WOCI" v3 */

#define THEME_DARK  1

/* Shutter key sent by the Remote Camera app. */
#define SHUTTER_VOLUME_UP 0
#define SHUTTER_ENTER     1

typedef struct {
    uint32_t magic;
    int32_t sleep_sec;      /* 0 = never */
    int32_t tz;             /* index in TZ_NAMES */
    int32_t weather_loc;    /* index in WEATHER_LOCATIONS */
    uint8_t theme;          /* THEME_DARK */
    uint8_t brightness;     /* 20..100 */
    uint8_t shutter_key;    /* SHUTTER_* */
    uint8_t haptic_enabled; /* 0 = off */
    uint8_t haptic_level;   /* 1..5 */
} settings_t;

void settings_load(void);
void settings_defaults(void);
settings_t *settings(void);
void settings_save(void);
void settings_apply_tz(void);

extern const char *const TZ_NAMES[];
extern const char *const TZ_POSIX[];
extern const int TZ_COUNT;
