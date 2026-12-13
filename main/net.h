#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "esp_wifi.h"

esp_err_t net_init(void);
bool net_started(void);

int net_scan(wifi_ap_record_t *out, int max);
bool net_connect(const char *ssid, const char *pass, int timeout_ms);
void net_disconnect(void);
bool net_connected(void);
int net_rssi(void);
const char *net_ip(void);

/* SNTP: fetch UTC once, then persist it to the RTC chip. */
bool net_sync_time(int timeout_ms);

/* Saved credentials (NVS). */
bool net_saved_credentials(char *ssid, size_t ssid_cap, char *pass, size_t pass_cap);
void net_save_credentials(const char *ssid, const char *pass);
void net_forget(void);
