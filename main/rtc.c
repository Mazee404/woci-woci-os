#include "rtc.h"

#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "board.h"

static const char *TAG = "rtc";
static i2c_master_dev_handle_t s_dev;

static time_t utc_mktime(const struct tm *t)
{
    int y = t->tm_year + 1900;
    int m = t->tm_mon + 1;
    int d = t->tm_mday;
    if (m <= 2) y -= 1;
    int era = (y >= 0 ? y : y - 399) / 400;
    int yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    int64_t days = (int64_t)era * 146097 + doe - 719468;
    return (time_t)(days * 86400 + t->tm_hour * 3600 + t->tm_min * 60 + t->tm_sec);
}

static time_t build_time(void)
{
    static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    char mon[4] = { 0 };
    int day = 1, year = 2026, hour = 0, min = 0, sec = 0;
    sscanf(__DATE__, "%3s %d %d", mon, &day, &year);
    sscanf(__TIME__, "%d:%d:%d", &hour, &min, &sec);
    const char *m = strstr(months, mon);
    struct tm t = { 0 };
    t.tm_year = year - 1900;
    t.tm_mon = m ? (int)(m - months) / 3 : 0;
    t.tm_mday = day;
    t.tm_hour = hour;
    t.tm_min = min;
    t.tm_sec = sec;
    return utc_mktime(&t);
}

static uint8_t bcd2bin(uint8_t v) { return (uint8_t)((v >> 4) * 10 + (v & 0x0F)); }
static uint8_t bin2bcd(uint8_t v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }

static bool read_regs(uint8_t reg, uint8_t *buf, size_t len)
{
    if (!s_dev) return false;
    return i2c_master_transmit_receive(s_dev, &reg, 1, buf, len, 100) == ESP_OK;
}

static bool write_regs(uint8_t reg, const uint8_t *buf, size_t len)
{
    if (!s_dev) return false;
    uint8_t tmp[16];
    if (len > sizeof(tmp) - 1) return false;
    tmp[0] = reg;
    memcpy(&tmp[1], buf, len);
    return i2c_master_transmit(s_dev, tmp, len + 1, 100) == ESP_OK;
}

esp_err_t rtc_chip_init(void)
{
    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = 0x51,
        .scl_speed_hz = 400000,
    };
    esp_err_t err = i2c_master_bus_add_device(board_i2c_bus(), &cfg, &s_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "add device failed: %s", esp_err_to_name(err));
        return err;
    }

    uint8_t ctrl = 0x00; /* 24h mode, clock running */
    write_regs(0x00, &ctrl, 1);

    struct tm t;
    if (!rtc_read_utc(&t) || t.tm_year < 124) {
        ESP_LOGW(TAG, "RTC not set, using build time");
        rtc_set_utc(build_time());
    }
    rtc_system_from_chip();
    return ESP_OK;
}

bool rtc_read_utc(struct tm *out)
{
    uint8_t b[7];
    if (!read_regs(0x04, b, sizeof(b))) return false;
    if (b[0] & 0x80) return false; /* oscillator stopped */

    memset(out, 0, sizeof(*out));
    out->tm_sec = bcd2bin(b[0] & 0x7F);
    out->tm_min = bcd2bin(b[1] & 0x7F);
    out->tm_hour = bcd2bin(b[2] & 0x3F);
    out->tm_mday = bcd2bin(b[3] & 0x3F);
    out->tm_wday = bcd2bin(b[4] & 0x07);
    out->tm_mon = bcd2bin(b[5] & 0x1F) - 1;
    out->tm_year = bcd2bin(b[6]) + 100;

    if (out->tm_year < 120 || out->tm_mon < 0 || out->tm_mon > 11 ||
        out->tm_mday < 1 || out->tm_mday > 31) {
        return false;
    }
    return true;
}

void rtc_set_utc(time_t t)
{
    struct tm g;
    gmtime_r(&t, &g);
    uint8_t b[7] = {
        bin2bcd((uint8_t)g.tm_sec),
        bin2bcd((uint8_t)g.tm_min),
        bin2bcd((uint8_t)g.tm_hour),
        bin2bcd((uint8_t)g.tm_mday),
        bin2bcd((uint8_t)(g.tm_wday + 1)),
        bin2bcd((uint8_t)(g.tm_mon + 1)),
        bin2bcd((uint8_t)(g.tm_year - 100)),
    };
    write_regs(0x04, b, sizeof(b));
}

void rtc_set_system_from_build(void)
{
    struct timeval tv = { .tv_sec = build_time(), .tv_usec = 0 };
    settimeofday(&tv, NULL);
}

void rtc_system_from_chip(void)
{
    struct tm t;
    if (!rtc_read_utc(&t)) return;
    time_t tt = utc_mktime(&t);
    struct timeval tv = { .tv_sec = tt, .tv_usec = 0 };
    settimeofday(&tv, NULL);
}

void rtc_chip_from_system(void)
{
    rtc_set_utc(time(NULL));
}

time_t rtc_now(void)
{
    return time(NULL);
}
