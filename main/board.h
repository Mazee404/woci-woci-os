#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

/* ------------------------------------------------------------------ */
/* woci/woci os - Elecrow CrowPanel 2.01" HMI ESP32 watch              */
/* ESP32-S3R8, GC9309 240x296 IPS, AXS5106L touch, PCF8563 RTC         */
/* ------------------------------------------------------------------ */

#define WOCI_LCD_H_RES 240
#define WOCI_LCD_V_RES 296

/* Power / display */
#define WOCI_PIN_LCD_POWER       40   /* active low */
#define WOCI_PIN_PERIPHERAL_PWR  47   /* active high */
#define WOCI_PIN_LCD_BACKLIGHT   13
#define WOCI_PIN_LCD_TE          21
#define WOCI_PIN_LCD_RST          6
#define WOCI_PIN_LCD_DC          10
#define WOCI_PIN_LCD_CS           9
#define WOCI_PIN_LCD_SCK          7
#define WOCI_PIN_LCD_MOSI         8

/* Shared I2C: touch, RTC, accelerometer */
#define WOCI_PIN_I2C_SCL          3
#define WOCI_PIN_I2C_SDA          4
#define WOCI_PIN_TOUCH_INT        2
#define WOCI_PIN_TOUCH_RST        5

/* Rotary encoder */
#define WOCI_PIN_ENC_A           20
#define WOCI_PIN_ENC_B           19
#define WOCI_PIN_ENC_BTN         18
#define WOCI_PIN_BOOT             0

/* Battery */
#define WOCI_PIN_BAT_ADC          1
#define WOCI_PIN_BAT_CHARGE      15

/* Audio (unused in v0.1, kept for voice control later) */
#define WOCI_PIN_AUDIO_EN        48   /* active low */
#define WOCI_PIN_I2S_DATA        41
#define WOCI_PIN_I2S_BCLK        42
#define WOCI_PIN_I2S_LRCLK       46
#define WOCI_PIN_MIC_CLK         12
#define WOCI_PIN_MIC_DATA        11

/* Misc */
#define WOCI_PIN_VIB             45
#define WOCI_PIN_LED             16

esp_err_t board_init(void);
i2c_master_bus_handle_t board_i2c_bus(void);

void board_backlight_set(int percent);   /* 0..100 */
void board_backlight_on(bool on);

/* Battery: voltage in volts and 0..100 percentage. */
bool battery_read(float *volts, int *percent);
bool battery_charging(void);

/* Low power */
void board_light_sleep(void);
void board_sleep_wakeup_config(void);

const char *board_chip_name(void);
