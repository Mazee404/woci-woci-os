#include "net.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "nvs.h"
#include "rtc.h"

static const char *TAG = "net";

#define BIT_OK    BIT0
#define BIT_FAIL  BIT1

static bool s_started;
static bool s_connected;
static EventGroupHandle_t s_events;
static char s_ip[20];

/* Credentials kept in RAM for automatic reconnection. */
static char s_ssid[33];
static char s_pass[65];
static bool s_have_cred;
static bool s_user_disconnect;
static int s_retry_count;
static esp_timer_handle_t s_retry_timer;

static void schedule_retry(void);

static void retry_cb(void *arg)
{
    (void)arg;
    if (s_connected || s_user_disconnect || !s_have_cred) return;

    ESP_LOGI(TAG, "reconnect attempt %d", s_retry_count + 1);
    if (esp_wifi_connect() != ESP_OK) schedule_retry();
}

static void schedule_retry(void)
{
    if (!s_retry_timer || s_connected || s_user_disconnect || !s_have_cred) return;

    int shift = s_retry_count > 4 ? 4 : s_retry_count;
    int delay_ms = 1000 << shift;          /* 1, 2, 4, 8, 16 s */
    if (s_retry_count < 16) s_retry_count++;

    esp_timer_stop(s_retry_timer);
    esp_timer_start_once(s_retry_timer, (uint64_t)delay_ms * 1000);
}

static void event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;

    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_event_sta_disconnected_t *ev = (wifi_event_sta_disconnected_t *)data;
        s_connected = false;
        s_ip[0] = '\0';
        xEventGroupSetBits(s_events, BIT_FAIL);
        xEventGroupClearBits(s_events, BIT_OK);
        ESP_LOGW(TAG, "disconnected (reason %d)", ev ? ev->reason : -1);
        schedule_retry();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *ev = (ip_event_got_ip_t *)data;
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&ev->ip_info.ip));
        s_connected = true;
        s_retry_count = 0;
        if (s_retry_timer) esp_timer_stop(s_retry_timer);
        xEventGroupSetBits(s_events, BIT_OK);
        xEventGroupClearBits(s_events, BIT_FAIL);
        ESP_LOGI(TAG, "got ip %s", s_ip);
    }
}

esp_err_t net_init(void)
{
    if (s_started) return ESP_OK;

    s_events = xEventGroupCreate();
    if (!s_events) return ESP_ERR_NO_MEM;

    const esp_timer_create_args_t timer_args = {
        .callback = retry_cb,
        .name = "wifi_retry",
    };
    esp_timer_create(&timer_args, &s_retry_timer);

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                                        event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                                        event_handler, NULL, NULL));

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));

    esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW_HT20);
    esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G |
                                         WIFI_PROTOCOL_11N);

    s_have_cred = net_saved_credentials(s_ssid, sizeof(s_ssid),
                                        s_pass, sizeof(s_pass));
    s_user_disconnect = false;
    s_retry_count = 0;

    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_set_country_code("SI", true);
    esp_wifi_set_ps(WIFI_PS_MIN_MODEM);

    s_started = true;
    ESP_LOGI(TAG, "wifi started (saved network: %s)", s_have_cred ? "yes" : "no");

    if (s_have_cred) {
        wifi_config_t wc = { 0 };
        snprintf((char *)wc.sta.ssid, sizeof(wc.sta.ssid), "%.31s", s_ssid);
        snprintf((char *)wc.sta.password, sizeof(wc.sta.password), "%.63s", s_pass);
        wc.sta.threshold.authmode = WIFI_AUTH_OPEN;
        esp_wifi_set_config(WIFI_IF_STA, &wc);
        esp_wifi_connect();
    }
    return ESP_OK;
}

bool net_started(void)
{
    return s_started;
}

int net_scan(wifi_ap_record_t *out, int max)
{
    /* The UI can be opened before the Wi-Fi driver has finished starting. */
    for (int i = 0; i < 30 && !s_started; i++) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    if (!s_started || max <= 0) return 0;

    wifi_scan_config_t sc = { 0 };
    sc.show_hidden = true;
    sc.scan_type = WIFI_SCAN_TYPE_ACTIVE;
    sc.scan_time.active.min = 100;
    sc.scan_time.active.max = 360;

    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < 4; attempt++) {
        err = esp_wifi_scan_start(&sc, true);
        if (err == ESP_OK) break;
        ESP_LOGW(TAG, "scan start failed (%s), retry %d", esp_err_to_name(err), attempt + 1);
        vTaskDelay(pdMS_TO_TICKS(250));
    }
    if (err != ESP_OK) return -1;

    uint16_t num = (uint16_t)max;
    err = esp_wifi_scan_get_ap_records(&num, out);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "scan get records failed: %s", esp_err_to_name(err));
        return -1;
    }

    /* Strongest first: the list shows only a few rows, so the network the
       user is most likely to pick must be at the top. */
    for (int i = 1; i < (int)num; i++) {
        wifi_ap_record_t tmp = out[i];
        int j = i - 1;
        while (j >= 0 && out[j].rssi < tmp.rssi) {
            out[j + 1] = out[j];
            j--;
        }
        out[j + 1] = tmp;
    }
    return (int)num;
}

bool net_connect(const char *ssid, const char *pass, int timeout_ms)
{
    if (!s_started) return false;

    snprintf(s_ssid, sizeof(s_ssid), "%.32s", ssid);
    snprintf(s_pass, sizeof(s_pass), "%.64s", pass ? pass : "");
    s_have_cred = true;
    s_user_disconnect = false;
    s_retry_count = 0;

    wifi_config_t wc = { 0 };
    snprintf((char *)wc.sta.ssid, sizeof(wc.sta.ssid), "%.31s", ssid);
    snprintf((char *)wc.sta.password, sizeof(wc.sta.password), "%.63s", s_pass);
    wc.sta.threshold.authmode = WIFI_AUTH_OPEN;
    wc.sta.listen_interval = 3;
    wc.sta.pmf_cfg.capable = true;

    if (esp_wifi_set_config(WIFI_IF_STA, &wc) != ESP_OK) return false;

    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(150));
    xEventGroupClearBits(s_events, BIT_OK | BIT_FAIL);
    s_connected = false;

    if (esp_wifi_connect() != ESP_OK) {
        schedule_retry();
        return false;
    }

    EventBits_t bits = xEventGroupWaitBits(s_events, BIT_OK | BIT_FAIL, pdFALSE, pdFALSE,
                                           pdMS_TO_TICKS(timeout_ms));
    if (bits & BIT_OK) return true;

    schedule_retry();
    return false;
}

void net_disconnect(void)
{
    if (!s_started) return;
    s_user_disconnect = true;
    if (s_retry_timer) esp_timer_stop(s_retry_timer);
    esp_wifi_disconnect();
    s_connected = false;
    s_ip[0] = '\0';
}

bool net_connected(void)
{
    return s_connected;
}

int net_rssi(void)
{
    wifi_ap_record_t ap;
    if (!s_started || esp_wifi_sta_get_ap_info(&ap) != ESP_OK) return -127;
    return ap.rssi;
}

const char *net_ip(void)
{
    return s_ip;
}

bool net_sync_time(int timeout_ms)
{
    if (!s_connected) return false;

    static bool s_sntp_started;
    if (!s_sntp_started) {
        esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
        esp_sntp_setservername(0, "pool.ntp.org");
        esp_sntp_init();
        s_sntp_started = true;
    }

    int waited = 0;
    while (esp_sntp_get_sync_status() == SNTP_SYNC_STATUS_RESET &&
           waited < timeout_ms) {
        vTaskDelay(pdMS_TO_TICKS(100));
        waited += 100;
    }

    if (esp_sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED) {
        rtc_chip_from_system();
        ESP_LOGI(TAG, "time synchronised from NTP");
        return true;
    }
    ESP_LOGW(TAG, "NTP sync timeout");
    return false;
}

/* ------------------------------------------------------------------ */
/* Credentials                                                         */
/* ------------------------------------------------------------------ */
bool net_saved_credentials(char *ssid, size_t ssid_cap, char *pass, size_t pass_cap)
{
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READONLY, &h) != ESP_OK) return false;

    size_t sl = ssid_cap, pl = pass_cap;
    bool ok = nvs_get_str(h, "ssid", ssid, &sl) == ESP_OK;
    if (ok && pass) {
        if (nvs_get_str(h, "pass", pass, &pl) != ESP_OK) pass[0] = '\0';
    }
    nvs_close(h);
    return ok;
}

void net_save_credentials(const char *ssid, const char *pass)
{
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_str(h, "ssid", ssid);
    nvs_set_str(h, "pass", pass ? pass : "");
    nvs_commit(h);
    nvs_close(h);

    snprintf(s_ssid, sizeof(s_ssid), "%.32s", ssid);
    snprintf(s_pass, sizeof(s_pass), "%.64s", pass ? pass : "");
    s_have_cred = true;
}

void net_forget(void)
{
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READWRITE, &h) == ESP_OK) {
        nvs_erase_all(h);
        nvs_commit(h);
        nvs_close(h);
    }
    s_have_cred = false;
    s_user_disconnect = true;
    if (s_retry_timer) esp_timer_stop(s_retry_timer);
}
