#pragma once
#include <stdint.h>
#include "esp_err.h"
typedef const char *esp_event_base_t;
inline const char *WIFI_EVENT = "WIFI_EVENT";
inline const char *IP_EVENT = "IP_EVENT";
#define ESP_EVENT_ANY_ID -1
#define WIFI_EVENT_SCAN_DONE 1
#define WIFI_EVENT_STA_CONNECTED 2
#define WIFI_EVENT_STA_DISCONNECTED 3
#define IP_EVENT_STA_GOT_IP 4
typedef void (*esp_event_handler_t)(void*, esp_event_base_t, int32_t, void*);
static inline esp_err_t esp_event_loop_create_default(){return ESP_OK;}
inline esp_event_handler_t sim_event;
static inline esp_err_t esp_event_handler_instance_register(esp_event_base_t,int32_t,esp_event_handler_t cb,void*,void**){sim_event=cb; return ESP_OK;}
