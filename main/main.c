#include <stdio.h>

#include "board.h"
#include "ble_hid.h"
#include "clock.h"
#include "display.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "haptic.h"
#include "input.h"
#include "net.h"
#include "nvs_flash.h"
#include "os.h"
#include "rtc.h"
#include "settings.h"
#include "touch.h"
#include "weather.h"

static const char *TAG = "woci";

static void wifi_probe_task(void *arg)
{
    (void)arg;
    static wifi_ap_record_t aps[8];
    int n = net_scan(aps, 8);
    ESP_LOGI(TAG, "wifi probe: %d networks", n);
    for (int i = 0; i < n && i < 8; i++) {
        ESP_LOGI(TAG, "  ap[%d] \"%s\" rssi=%d auth=%d", i, aps[i].ssid,
                 aps[i].rssi, (int)aps[i].authmode);
    }
    vTaskDelete(NULL);
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    settings_load();
    settings_apply_tz();

    ESP_LOGI(TAG, "woci/woci os 0.1 on %s", board_chip_name());
    ESP_ERROR_CHECK(board_init());
    board_backlight_set(settings()->brightness);

    err = haptic_init();
    if (err != ESP_OK) ESP_LOGW(TAG, "vibration motor init failed: %s", esp_err_to_name(err));

    /* Re-apply after the haptic PWM setup so the backlight duty is definitely
       written to its own channel. */
    board_backlight_set(settings()->brightness);

    ESP_ERROR_CHECK(display_init());
    ESP_ERROR_CHECK(touch_init());
    ESP_ERROR_CHECK(input_init());
    ESP_ERROR_CHECK(rtc_chip_init());

    weather_init();

    ESP_ERROR_CHECK(net_init());
    xTaskCreate(wifi_probe_task, "wifi_probe", 4096, NULL, 3, NULL);
    os_start();

    err = ble_hid_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "BLE HID init failed: %s", esp_err_to_name(err));
    }

    ESP_LOGI(TAG, "boot complete");

    input_event_t ev;
    while (true) {
        while (input_poll(&ev, 0)) {
            os_note_activity();
            if (ev.type == INPUT_ROTATE) os_input_rotate(ev.delta);
            else if (ev.type == INPUT_CONFIRM) os_input_confirm();
            else if (ev.type == INPUT_BACK) os_go_home();
        }

        touch_state_t tst;
        touch_get(&tst);
        if (tst.pressed) os_note_activity();

        os_idle_check();
        clock_poll();

        uint32_t idle = lv_timer_handler();
        /* Navigate only after the LVGL handler returns: deleting the old
           screen inside a callback would free the object being processed. */
        os_service();
        if (idle < 1) idle = 1;
        if (idle > 5) idle = 5;
        vTaskDelay(pdMS_TO_TICKS(idle));
    }
}
