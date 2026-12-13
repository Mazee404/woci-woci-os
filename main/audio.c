#include "audio.h"

#include <string.h>
#include "board.h"
#include "driver/gpio.h"
#include "driver/i2s_pdm.h"
#include "driver/i2s_std.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"

static const char *TAG = "audio";

#define AUDIO_RATE   16000
#define BLOCK_SAMPLES 512
#define RECORD_MS    2000
#define RECORD_SAMPLES ((AUDIO_RATE * RECORD_MS) / 1000)

/* One period of a sine wave, scaled to keep the amplifier happy. */
static const int16_t s_sine[32] = {
    0, 2451, 4713, 6631, 8095, 9019, 9420, 9284,
    8610, 7436, 5881, 4027, 2079, 0, -2079, -4027,
    -5881, -7436, -8610, -9284, -9420, -9019, -8095, -6631,
    -4713, -2451, 0, 2451, 4713, 6631, 8095, 9019,
};

static int16_t s_buf[BLOCK_SAMPLES];

static esp_err_t amp_gpio_init(void)
{
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << WOCI_PIN_AUDIO_EN,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "amp gpio");
    gpio_set_level(WOCI_PIN_AUDIO_EN, 1); /* muted */
    return ESP_OK;
}

static esp_err_t write_tone(i2s_chan_handle_t tx, int freq, int ms)
{
    uint32_t phase = 0;
    uint32_t inc = ((uint32_t)freq << 16) / AUDIO_RATE;
    int total = (AUDIO_RATE * ms) / 1000;
    if (total < 1) total = 1;

    while (total > 0) {
        int n = total > BLOCK_SAMPLES ? BLOCK_SAMPLES : total;
        for (int i = 0; i < n; i++) {
            s_buf[i] = s_sine[(phase >> 16) & 31];
            phase += inc;
        }
        size_t written = 0;
        if (i2s_channel_write(tx, s_buf, (size_t)n * sizeof(int16_t), &written,
                              pdMS_TO_TICKS(500)) != ESP_OK) {
            return ESP_FAIL;
        }
        total -= n;
    }
    return ESP_OK;
}

static esp_err_t std_tx_open(i2s_chan_handle_t *out)
{
    i2s_chan_config_t ch = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    ch.auto_clear = true;
    i2s_chan_handle_t tx = NULL;
    ESP_RETURN_ON_ERROR(i2s_new_channel(&ch, &tx, NULL), TAG, "i2s new tx");

    i2s_std_config_t cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_RATE),
        .slot_cfg = I2S_STD_MSB_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,
                                                   I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = WOCI_PIN_I2S_BCLK,
            .ws = WOCI_PIN_I2S_LRCLK,
            .dout = WOCI_PIN_I2S_DATA,
            .din = I2S_GPIO_UNUSED,
        },
    };

    esp_err_t err = i2s_channel_init_std_mode(tx, &cfg);
    if (err == ESP_OK) err = i2s_channel_enable(tx);
    if (err != ESP_OK) {
        i2s_del_channel(tx);
        return err;
    }
    *out = tx;
    return ESP_OK;
}

/* A short rising chime: C5 - E5 - G5 - C6. */
static esp_err_t play_chime(i2s_chan_handle_t tx)
{
    static const int notes[] = { 523, 659, 784, 1047 };
    for (int i = 0; i < 4; i++) {
        esp_err_t err = write_tone(tx, notes[i], 160);
        if (err != ESP_OK) return err;
        err = write_tone(tx, 0, 25);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}

esp_err_t audio_speaker_test(void)
{
    ESP_RETURN_ON_ERROR(amp_gpio_init(), TAG, "amp");

    i2s_chan_handle_t tx = NULL;
    esp_err_t err = std_tx_open(&tx);
    if (err != ESP_OK) return err;

    gpio_set_level(WOCI_PIN_AUDIO_EN, 0); /* enable amplifier */
    play_chime(tx);
    gpio_set_level(WOCI_PIN_AUDIO_EN, 1); /* mute again */

    i2s_channel_disable(tx);
    i2s_del_channel(tx);
    ESP_LOGI(TAG, "speaker test done");
    return ESP_OK;
}

esp_err_t audio_record_playback(void)
{
    ESP_RETURN_ON_ERROR(amp_gpio_init(), TAG, "amp");

    size_t bytes = (size_t)RECORD_SAMPLES * sizeof(int16_t);
    int16_t *pcm = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pcm) pcm = heap_caps_malloc(bytes, MALLOC_CAP_8BIT);
    if (!pcm) {
        ESP_LOGE(TAG, "no memory for %u byte recording", (unsigned)bytes);
        return ESP_ERR_NO_MEM;
    }

    /* --- Record from the PDM microphone ------------------------------ */
    i2s_chan_config_t ch = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    ch.auto_clear = true;
    i2s_chan_handle_t rx = NULL;
    esp_err_t err = i2s_new_channel(&ch, NULL, &rx);
    if (err != ESP_OK) {
        heap_caps_free(pcm);
        return err;
    }

    i2s_pdm_rx_config_t rx_cfg = {
        .clk_cfg = I2S_PDM_RX_CLK_DEFAULT_CONFIG(AUDIO_RATE),
        .slot_cfg = I2S_PDM_RX_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,
                                                   I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .clk = WOCI_PIN_MIC_CLK,
            .din = WOCI_PIN_MIC_DATA,
            .invert_flags = { .clk_inv = false },
        },
    };

    err = i2s_channel_init_pdm_rx_mode(rx, &rx_cfg);
    if (err == ESP_OK) err = i2s_channel_enable(rx);
    if (err != ESP_OK) {
        i2s_del_channel(rx);
        heap_caps_free(pcm);
        ESP_LOGE(TAG, "mic init failed: %s", esp_err_to_name(err));
        return err;
    }

    size_t got_total = 0;
    while (got_total < bytes) {
        size_t got = 0;
        err = i2s_channel_read(rx, (uint8_t *)pcm + got_total, bytes - got_total,
                               &got, pdMS_TO_TICKS(500));
        if (err != ESP_OK || got == 0) break;
        got_total += got;
    }

    i2s_channel_disable(rx);
    i2s_del_channel(rx);

    int n = (int)(got_total / sizeof(int16_t));
    if (n < AUDIO_RATE / 4) {
        ESP_LOGE(TAG, "recording too short (%d samples)", n);
        heap_caps_free(pcm);
        return ESP_FAIL;
    }

    /* Remove the DC offset and bring quiet speech up to an audible level. */
    long long sum = 0;
    for (int i = 0; i < n; i++) sum += pcm[i];
    int mean = (int)(sum / n);

    int peak = 0;
    for (int i = 0; i < n; i++) {
        int v = pcm[i] - mean;
        int a = v < 0 ? -v : v;
        if (a > peak) peak = a;
    }

    int gain_q8 = 256;
    if (peak > 0) {
        gain_q8 = (int)((24000LL << 8) / peak);
        if (gain_q8 < 256) gain_q8 = 256;   /* never attenuate */
        if (gain_q8 > 8 * 256) gain_q8 = 8 * 256;
    }
    for (int i = 0; i < n; i++) {
        int v = ((pcm[i] - mean) * gain_q8) >> 8;
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        pcm[i] = (int16_t)v;
    }
    ESP_LOGI(TAG, "recorded %d samples, peak %d, gain x%d", n, peak, gain_q8 / 256);

    /* --- Play it back on the speaker -------------------------------- */
    i2s_chan_handle_t tx = NULL;
    err = std_tx_open(&tx);
    if (err != ESP_OK) {
        heap_caps_free(pcm);
        return err;
    }

    gpio_set_level(WOCI_PIN_AUDIO_EN, 0); /* enable amplifier */
    int done = 0;
    while (done < n) {
        int chunk = (n - done) > BLOCK_SAMPLES ? BLOCK_SAMPLES : (n - done);
        size_t written = 0;
        err = i2s_channel_write(tx, &pcm[done], (size_t)chunk * sizeof(int16_t),
                                &written, pdMS_TO_TICKS(500));
        if (err != ESP_OK) break;
        done += chunk;
    }
    write_tone(tx, 0, 80);
    gpio_set_level(WOCI_PIN_AUDIO_EN, 1); /* mute again */

    i2s_channel_disable(tx);
    i2s_del_channel(tx);
    heap_caps_free(pcm);

    ESP_LOGI(TAG, "record & playback done");
    return err;
}

int audio_mic_test(int *rms_out)
{
    if (rms_out) *rms_out = 0;

    i2s_chan_config_t ch = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    i2s_chan_handle_t rx = NULL;
    if (i2s_new_channel(&ch, NULL, &rx) != ESP_OK) return -1;

    i2s_pdm_rx_config_t cfg = {
        .clk_cfg = I2S_PDM_RX_CLK_DEFAULT_CONFIG(AUDIO_RATE),
        .slot_cfg = I2S_PDM_RX_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,
                                                   I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .clk = WOCI_PIN_MIC_CLK,
            .din = WOCI_PIN_MIC_DATA,
            .invert_flags = { .clk_inv = false },
        },
    };

    esp_err_t err = i2s_channel_init_pdm_rx_mode(rx, &cfg);
    if (err == ESP_OK) err = i2s_channel_enable(rx);
    if (err != ESP_OK) {
        i2s_del_channel(rx);
        ESP_LOGE(TAG, "mic init failed: %s", esp_err_to_name(err));
        return -1;
    }

    int peak = 0;
    long long square_sum = 0;
    size_t total = 0;

    for (int b = 0; b < 8; b++) {
        size_t got = 0;
        if (i2s_channel_read(rx, s_buf, sizeof(s_buf), &got,
                             pdMS_TO_TICKS(500)) != ESP_OK) break;
        int n = (int)(got / sizeof(int16_t));
        for (int i = 0; i < n; i++) {
            int v = s_buf[i];
            int a = v < 0 ? -v : v;
            if (a > peak) peak = a;
            square_sum += (long long)v * v;
        }
        total += (size_t)n;
    }

    i2s_channel_disable(rx);
    i2s_del_channel(rx);

    if (total == 0) return -1;
    if (rms_out) {
        /* Integer square root keeps this dependency-free. */
        long long mean = square_sum / (long long)total;
        long long r = 0, bit = 1LL << 30;
        while (bit > mean) bit >>= 2;
        while (bit != 0) {
            if (mean >= r + bit) {
                mean -= r + bit;
                r = (r >> 1) + bit;
            } else {
                r >>= 1;
            }
            bit >>= 2;
        }
        *rms_out = (int)r;
    }

    ESP_LOGI(TAG, "mic test: peak=%d", peak);
    return peak;
}
