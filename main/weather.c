#include "weather.h"

#include <stdio.h>
#include <string.h>
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "settings.h"

static const char *TAG = "weather";

const weather_location_t WEATHER_LOCATIONS[] = {
    { "Koper, Slovenia",    45.5481f, 13.7302f },
    { "Ljubljana, Slovenia",46.0569f, 14.5058f },
    { "Trieste, Italy",     45.6495f, 13.7768f },
    { "Venice, Italy",      45.4408f, 12.3155f },
    { "Rome, Italy",        41.9028f, 12.4964f },
    { "London, UK",         51.5072f, -0.1276f },
    { "New York, USA",      40.7128f, -74.0060f },
    { "Tokyo, Japan",       35.6762f, 139.6503f },
};
const int WEATHER_LOC_COUNT = sizeof(WEATHER_LOCATIONS) / sizeof(WEATHER_LOCATIONS[0]);

static weather_t s_weather;
static SemaphoreHandle_t s_lock;
static volatile bool s_busy;

typedef struct {
    char buf[1024];
    int len;
} http_acc_t;

static esp_err_t http_event(esp_http_client_event_t *ev)
{
    http_acc_t *acc = ev->user_data;
    if (ev->event_id == HTTP_EVENT_ON_DATA && acc) {
        int room = (int)sizeof(acc->buf) - 1 - acc->len;
        if (room > 0) {
            int n = ev->data_len < room ? ev->data_len : room;
            memcpy(acc->buf + acc->len, ev->data, n);
            acc->len += n;
            acc->buf[acc->len] = '\0';
        }
    }
    return ESP_OK;
}

static void refresh_task(void *arg)
{
    (void)arg;

    settings_t *cfg = settings();
    int idx = cfg->weather_loc;
    if (idx < 0 || idx >= WEATHER_LOC_COUNT) idx = 0;
    const weather_location_t *loc = &WEATHER_LOCATIONS[idx];

    char url[256];
    snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&current=temperature_2m,weather_code&timezone=auto",
             loc->lat, loc->lon);

    http_acc_t acc = { 0 };
    esp_http_client_config_t cfg_http = {
        .url = url,
        .timeout_ms = 12000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = http_event,
        .user_data = &acc,
    };

    esp_http_client_handle_t cli = esp_http_client_init(&cfg_http);
    if (!cli) {
        ESP_LOGE(TAG, "http init failed");
        s_busy = false;
        vTaskDelete(NULL);
        return;
    }

    esp_err_t err = esp_http_client_perform(cli);
    int status = esp_http_client_get_status_code(cli);
    esp_http_client_cleanup(cli);

    if (err != ESP_OK || status != 200) {
        ESP_LOGW(TAG, "fetch failed (err=%s status=%d)", esp_err_to_name(err), status);
        s_busy = false;
        vTaskDelete(NULL);
        return;
    }

    cJSON *root = cJSON_Parse(acc.buf);
    cJSON *cur = root ? cJSON_GetObjectItem(root, "current") : NULL;
    cJSON *temp = cur ? cJSON_GetObjectItem(cur, "temperature_2m") : NULL;
    cJSON *code = cur ? cJSON_GetObjectItem(cur, "weather_code") : NULL;

    if (cJSON_IsNumber(temp) && cJSON_IsNumber(code)) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_weather.valid = true;
        s_weather.temp_c = (float)temp->valuedouble;
        s_weather.code = code->valueint;
        s_weather.updated = time(NULL);
        snprintf(s_weather.location, sizeof(s_weather.location), "%s", loc->name);
        xSemaphoreGive(s_lock);
        ESP_LOGI(TAG, "%s: %.1f C, code %d", loc->name, temp->valuedouble, code->valueint);
    } else {
        ESP_LOGW(TAG, "unexpected JSON: %.120s", acc.buf);
    }

    if (root) cJSON_Delete(root);
    s_busy = false;
    vTaskDelete(NULL);
}

void weather_init(void)
{
    s_lock = xSemaphoreCreateMutex();
}

void weather_refresh_async(void)
{
    if (!s_lock || s_busy) return;
    s_busy = true;
    if (xTaskCreate(refresh_task, "weather", 6144, NULL, 4, NULL) != pdPASS) {
        s_busy = false;
    }
}

void weather_get(weather_t *out)
{
    if (!out) return;
    if (!s_lock) {
        memset(out, 0, sizeof(*out));
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_weather;
    xSemaphoreGive(s_lock);
}

const char *weather_desc(int code)
{
    switch (code) {
    case 0: return "Clear";
    case 1: return "Mainly clear";
    case 2: return "Partly cloudy";
    case 3: return "Overcast";
    case 45: case 48: return "Fog";
    case 51: case 53: case 55: return "Drizzle";
    case 56: case 57: return "Freezing drizzle";
    case 61: case 63: case 65: return "Rain";
    case 66: case 67: return "Freezing rain";
    case 71: case 73: case 75: return "Snow";
    case 77: return "Snow grains";
    case 80: case 81: case 82: return "Rain showers";
    case 85: case 86: return "Snow showers";
    case 95: return "Thunderstorm";
    case 96: case 99: return "Thunderstorm, hail";
    default: return "Unknown";
    }
}

const char *weather_short(int code)
{
    switch (code) {
    case 0: return "Clear";
    case 1: return "Mostly clear";
    case 2: return "Partly cloudy";
    case 3: return "Overcast";
    case 45: case 48: return "Fog";
    case 51: case 53: case 55: case 56: case 57: return "Drizzle";
    case 61: case 63: case 65: case 66: case 67: return "Rain";
    case 71: case 73: case 75: case 77: return "Snow";
    case 80: case 81: case 82: return "Showers";
    case 85: case 86: return "Snow showers";
    case 95: case 96: case 99: return "Storm";
    default: return "--";
    }
}
