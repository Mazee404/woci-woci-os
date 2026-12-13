#include "ble_hid.h"

#include <string.h>
#include "esp_bt.h"
#include "esp_check.h"
#include "esp_hidd.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "host/ble_hs_adv.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"

static const char *TAG = "ble_hid";

void ble_store_config_init(void);

/* Keyboard report (ID 1) + Consumer Control report (ID 2). */
static const uint8_t s_report_map[] = {
    /* ---- Keyboard: used for the camera shutter ---- */
    0x05, 0x01,        /* Usage Page (Generic Desktop) */
    0x09, 0x06,        /* Usage (Keyboard) */
    0xA1, 0x01,        /* Collection (Application) */
    0x85, 0x01,        /*   Report ID (1) */
    0x05, 0x07,        /*   Usage Page (Keyboard/Keypad) */
    0x19, 0xE0,        /*   Usage Minimum (Left Control) */
    0x29, 0xE7,        /*   Usage Maximum (Right GUI) */
    0x15, 0x00,        /*   Logical Minimum (0) */
    0x25, 0x01,        /*   Logical Maximum (1) */
    0x75, 0x01,        /*   Report Size (1) */
    0x95, 0x08,        /*   Report Count (8) */
    0x81, 0x02,        /*   Input (Data,Var,Abs) */
    0x95, 0x01,        /*   Report Count (1) */
    0x75, 0x08,        /*   Report Size (8) */
    0x81, 0x01,        /*   Input (Const) */
    0x95, 0x06,        /*   Report Count (6) */
    0x75, 0x08,        /*   Report Size (8) */
    0x15, 0x00,        /*   Logical Minimum (0) */
    0x25, 0x65,        /*   Logical Maximum (101) */
    0x05, 0x07,        /*   Usage Page (Keyboard/Keypad) */
    0x19, 0x00,        /*   Usage Minimum (0) */
    0x29, 0x65,        /*   Usage Maximum (101) */
    0x81, 0x00,        /*   Input (Data,Array) */
    0xC0,              /* End Collection */

    /* ---- Consumer Control: media keys ---- */
    0x05, 0x0C,        /* Usage Page (Consumer) */
    0x09, 0x01,        /* Usage (Consumer Control) */
    0xA1, 0x01,        /* Collection (Application) */
    0x85, 0x02,        /*   Report ID (2) */
    0x15, 0x00,        /*   Logical Minimum (0) */
    0x25, 0x01,        /*   Logical Maximum (1) */
    0x75, 0x01,        /*   Report Size (1) */
    0x95, 0x0C,        /*   Report Count (12) */
    0x09, 0xB5,        /*   Usage (Scan Next Track)      bit 0 */
    0x09, 0xB6,        /*   Usage (Scan Previous Track)  bit 1 */
    0x09, 0xB3,        /*   Usage (Fast Forward)         bit 2 */
    0x09, 0xB4,        /*   Usage (Rewind)               bit 3 */
    0x09, 0xCD,        /*   Usage (Play/Pause)           bit 4 */
    0x09, 0xE2,        /*   Usage (Mute)                 bit 5 */
    0x09, 0xE9,        /*   Usage (Volume Increment)     bit 6 */
    0x09, 0xEA,        /*   Usage (Volume Decrement)     bit 7 */
    0x09, 0x30,        /*   Usage (Power)                bit 8 */
    0x09, 0x41,        /*   Usage (Menu Pick)            bit 9 */
    0x09, 0x42,        /*   Usage (Menu Up)              bit 10 */
    0x09, 0x43,        /*   Usage (Menu Down)            bit 11 */
    0x81, 0x02,        /*   Input (Data,Var,Abs) */
    0x95, 0x01,        /*   Report Count (1) */
    0x75, 0x04,        /*   Report Size (4) */
    0x81, 0x03,        /*   Input (Const) padding */
    0xC0,              /* End Collection */
};

static esp_hid_raw_report_map_t s_report_maps[] = {
    { .data = s_report_map, .len = sizeof(s_report_map) },
};

static esp_hid_device_config_t s_config = {
    .vendor_id = 0x303A,
    .product_id = 0x4001,
    .version = 0x0100,
    .device_name = BLE_HID_DEVICE_NAME,
    .manufacturer_name = "woci",
    .serial_number = "woci-0001",
    .report_maps = s_report_maps,
    .report_maps_len = 1,
};

typedef enum { TX_CONSUMER, TX_KEY } tx_kind_t;

typedef struct {
    tx_kind_t kind;
    uint16_t bits;
    uint8_t key;
} tx_item_t;

static QueueHandle_t s_q;
static esp_hidd_dev_t *s_dev;
static volatile bool s_connected;

static void host_task(void *param)
{
    (void)param;
    ESP_LOGI(TAG, "NimBLE host task started");
    nimble_port_run();
    ESP_LOGW(TAG, "NimBLE host task exited");
    nimble_port_freertos_deinit();
}

static void adv_start(void)
{
    ESP_LOGI(TAG, "adv_start called");
    struct ble_hs_adv_fields fields;
    memset(&fields, 0, sizeof(fields));

    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.appearance = ESP_HID_APPEARANCE_GENERIC;
    fields.appearance_is_present = 1;
    fields.tx_pwr_lvl = BLE_HS_ADV_TX_PWR_LVL_AUTO;
    fields.tx_pwr_lvl_is_present = 1;
    fields.name = (uint8_t *)BLE_HID_DEVICE_NAME;
    fields.name_len = strlen(BLE_HID_DEVICE_NAME);
    fields.name_is_complete = 1;

    static ble_uuid16_t hid_uuid = BLE_UUID16_INIT(0x1812);
    fields.uuids16 = &hid_uuid;
    fields.num_uuids16 = 1;
    fields.uuids16_is_complete = 1;

    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "adv fields rc=%d", rc);
        return;
    }

    struct ble_gap_adv_params params;
    memset(&params, 0, sizeof(params));
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    params.itvl_min = BLE_GAP_ADV_ITVL_MS(30);
    params.itvl_max = BLE_GAP_ADV_ITVL_MS(50);

    ble_hs_util_ensure_addr(0);
    uint8_t own_addr_type = BLE_OWN_ADDR_PUBLIC;
    ble_hs_id_infer_auto(0, &own_addr_type);

    rc = ble_gap_adv_start(own_addr_type, NULL, BLE_HS_FOREVER, &params,
                           NULL, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGE(TAG, "adv start rc=%d", rc);
    } else {
        ESP_LOGI(TAG, "advertising as \"%s\"", BLE_HID_DEVICE_NAME);
    }
}

static void hidd_event_cb(void *handler_args, esp_event_base_t base, int32_t id, void *event_data)
{
    (void)handler_args;
    (void)base;
    (void)event_data;

    switch ((esp_hidd_event_t)id) {
    case ESP_HIDD_START_EVENT:
        adv_start();
        break;
    case ESP_HIDD_CONNECT_EVENT:
        s_connected = true;
        ESP_LOGI(TAG, "phone connected");
        break;
    case ESP_HIDD_DISCONNECT_EVENT:
        s_connected = false;
        ESP_LOGI(TAG, "phone disconnected, advertising again");
        adv_start();
        break;
    default:
        break;
    }
}

static void ble_on_sync(void)
{
    ESP_LOGI(TAG, "host synced");
    adv_start();
}

static void ble_on_reset(int reason)
{
    ESP_LOGW(TAG, "host reset, reason=%d", reason);
}

static void tx_task(void *arg)
{
    (void)arg;
    tx_item_t it;

    while (true) {
        if (xQueueReceive(s_q, &it, portMAX_DELAY) != pdTRUE) continue;
        if (!s_connected || !s_dev) continue;

        if (it.kind == TX_CONSUMER) {
            uint8_t data[2] = { (uint8_t)(it.bits & 0xFF), (uint8_t)(it.bits >> 8) };
            esp_hidd_dev_input_set(s_dev, 0, 2, data, sizeof(data));
            vTaskDelay(pdMS_TO_TICKS(35));
            data[0] = data[1] = 0;
            esp_hidd_dev_input_set(s_dev, 0, 2, data, sizeof(data));
        } else {
            uint8_t data[8] = { 0 };
            data[2] = it.key;
            esp_hidd_dev_input_set(s_dev, 0, 1, data, sizeof(data));
            vTaskDelay(pdMS_TO_TICKS(35));
            memset(data, 0, sizeof(data));
            esp_hidd_dev_input_set(s_dev, 0, 1, data, sizeof(data));
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

esp_err_t ble_hid_init(void)
{
    s_q = xQueueCreate(16, sizeof(tx_item_t));
    if (!s_q) return ESP_ERR_NO_MEM;

    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_bt_controller_init(&bt_cfg), TAG, "controller init");
    ESP_RETURN_ON_ERROR(esp_bt_controller_enable(ESP_BT_MODE_BLE), TAG, "controller enable");
    ESP_RETURN_ON_ERROR(esp_nimble_init(), TAG, "nimble init");

    ble_svc_gap_device_name_set(BLE_HID_DEVICE_NAME);

    /* Just Works pairing: phones accept the watch without a passkey UI. */
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

    esp_err_t err = esp_hidd_dev_init(&s_config, ESP_HID_TRANSPORT_BLE,
                                     hidd_event_cb, &s_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_hidd_dev_init: %s", esp_err_to_name(err));
        return err;
    }

    /* Guarantee advertising as soon as the NimBLE host is synced. */
    ble_hs_cfg.sync_cb = ble_on_sync;
    ble_hs_cfg.reset_cb = ble_on_reset;

    ble_store_config_init();
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;

    xTaskCreate(tx_task, "hid_tx", 3072, NULL, 5, NULL);

    BaseType_t ok = xTaskCreatePinnedToCore(host_task, "nimble_host", 4096,
                                            NULL, 10, NULL, 0);
    if (ok != pdPASS) {
        ESP_LOGE(TAG, "cannot start NimBLE host task (int free %u)",
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "BLE HID ready (device name \"%s\")", BLE_HID_DEVICE_NAME);
    return ESP_OK;
}

bool ble_hid_connected(void)
{
    return s_connected;
}

const char *ble_hid_state(void)
{
    return s_connected ? "Connected" : "Pairing";
}

void ble_hid_restart_advertising(void)
{
    ble_gap_adv_stop();
    adv_start();
}

void ble_hid_forget_phones(void)
{
    ble_store_clear();
    ble_gap_adv_stop();
    adv_start();
}

static void tx_post(tx_item_t it)
{
    if (!s_q) return;
    xQueueSend(s_q, &it, 0);
}

void ble_hid_media(media_key_t key)
{
    uint16_t bit = 0;
    switch (key) {
    case MEDIA_PLAY_PAUSE: bit = 1u << 4; break;
    case MEDIA_NEXT:       bit = 1u << 0; break;
    case MEDIA_PREV:       bit = 1u << 1; break;
    case MEDIA_VOL_UP:     bit = 1u << 6; break;
    case MEDIA_VOL_DOWN:   bit = 1u << 7; break;
    case MEDIA_MUTE:       bit = 1u << 5; break;
    }
    tx_item_t it = { .kind = TX_CONSUMER, .bits = bit };
    tx_post(it);
}

void ble_hid_shutter(uint8_t shutter_key)
{
    tx_item_t it = { .kind = TX_KEY, .key = shutter_key == 1 ? 0x28 : 0x80 };
    tx_post(it);
}
