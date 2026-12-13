#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include "esp_err.h"

typedef struct {
    const char *name;
    float lat;
    float lon;
} weather_location_t;

extern const weather_location_t WEATHER_LOCATIONS[];
extern const int WEATHER_LOC_COUNT;

typedef struct {
    bool valid;
    float temp_c;
    int code;
    time_t updated;
    char location[32];
} weather_t;

void weather_init(void);

/* Start a background refresh for the currently selected location. */
void weather_refresh_async(void);

/* Thread-safe snapshot of the last successful reading. */
void weather_get(weather_t *out);

const char *weather_desc(int code);

/* Short glyph-ish text used in the clock header. */
const char *weather_short(int code);
