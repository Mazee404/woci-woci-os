#pragma once

#include "lvgl.h"

typedef struct {
    const char *name;
    void (*enter)(void);
} app_t;

extern const app_t app_home;
extern const app_t app_clock;
extern const app_t app_music;
extern const app_t app_camera;
extern const app_t app_weather;
extern const app_t app_settings;
extern const app_t app_wifi;
