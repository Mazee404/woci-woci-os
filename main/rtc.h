#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include "esp_err.h"

/* All RTC values are UTC; display conversion happens through localtime(). */
esp_err_t rtc_chip_init(void);
bool rtc_read_utc(struct tm *out);
void rtc_set_utc(time_t t);
void rtc_system_from_chip(void);
void rtc_set_system_from_build(void);
void rtc_chip_from_system(void);
time_t rtc_now(void);
