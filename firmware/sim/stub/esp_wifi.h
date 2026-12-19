#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
typedef enum {WIFI_MODE_STA=1} wifi_mode_t;
#define WIFI_IF_STA 0
#define WIFI_AUTH_OPEN 0
#define WIFI_AUTH_WPA2_PSK 3
typedef struct { uint8_t ssid[32]; uint8_t password[64]; struct { int authmode; } threshold; struct { bool capable; bool required; } pmf_cfg; } wifi_sta_config_t;
typedef struct { wifi_sta_config_t sta; } wifi_config_t;
typedef struct { uint8_t ssid[33]; int8_t rssi; int authmode; } wifi_ap_record_t;
typedef struct { bool show_hidden; } wifi_scan_config_t;
typedef struct { uint8_t ssid[32]; } wifi_event_sta_connected_t;
typedef struct { int dummy; } wifi_init_config_t;
#define WIFI_INIT_CONFIG_DEFAULT() wifi_init_config_t{}
static inline esp_err_t esp_wifi_init(void*){return ESP_OK;}
static inline esp_err_t esp_wifi_set_mode(int){return ESP_OK;}
static inline esp_err_t esp_wifi_start(){return ESP_OK;}
static inline esp_err_t esp_wifi_stop(){return ESP_OK;}
static inline esp_err_t esp_wifi_scan_start(wifi_scan_config_t*,bool){return ESP_OK;}
inline wifi_ap_record_t sim_aps[24];
static inline esp_err_t esp_wifi_scan_get_ap_records(uint16_t* n,wifi_ap_record_t* aps){for (unsigned i=0;i<*n;i++) aps[i]=sim_aps[i]; return ESP_OK;}
static inline esp_err_t esp_wifi_disconnect(){return ESP_OK;}
static inline esp_err_t esp_wifi_set_config(int,wifi_config_t*){return ESP_OK;}
static inline esp_err_t esp_wifi_connect(){return ESP_OK;}
static inline esp_err_t esp_wifi_deinit(){return ESP_OK;}
