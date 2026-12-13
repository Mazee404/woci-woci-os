#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef enum {
    MEDIA_PLAY_PAUSE = 0,
    MEDIA_NEXT,
    MEDIA_PREV,
    MEDIA_VOL_UP,
    MEDIA_VOL_DOWN,
    MEDIA_MUTE,
} media_key_t;

#define BLE_HID_DEVICE_NAME "woci watch"

esp_err_t ble_hid_init(void);
bool ble_hid_connected(void);
const char *ble_hid_state(void);

/* Stop advertising, clear paired devices and advertise again. */
void ble_hid_restart_advertising(void);
void ble_hid_forget_phones(void);

/* Queue a media key press (non blocking). */
void ble_hid_media(media_key_t key);

/* Queue a camera shutter key: SHUTTER_VOLUME_UP or SHUTTER_ENTER. */
void ble_hid_shutter(uint8_t shutter_key);
