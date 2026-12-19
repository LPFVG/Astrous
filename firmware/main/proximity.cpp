#include "proximity.h"
#include <cstdio>
#include <cstring>
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "cJSON.h"
#include "wifi_ui.h"
#include "chat_ui.h"
#include "eye_ui.h"

namespace {
constexpr const char *TAG = "PROX";
uint32_t s_last = 0;
bool s_busy = false;
}

namespace proximity {
void init() {}
void tick() {
    if (eyeui::state() == eyeui::ST_IDLE) return;   
    if (wifi_ui::is_open()) return;
    const uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
    if (!s_busy) {
        if (s_last && now - s_last < 15000) return;
        if (wifi_ui::proximity_scan()) s_busy = true;
        return;
    }
    if (!wifi_ui::proximity_done()) return;
    s_busy = false; s_last = now;
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "type", "proximity");
    uint8_t mac[6] = {};
    if (esp_wifi_get_mac(WIFI_IF_STA, mac) == ESP_OK) {
        char m[18]; std::snprintf(m, sizeof(m), "%02x:%02x:%02x:%02x:%02x:%02x", mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
        cJSON_AddStringToObject(root, "mac", m);
    }
    cJSON *aps = cJSON_CreateArray();
    int n = wifi_ui::proximity_count();
    for (int i = 0; i < n && i < 24; ++i) {
        char ssid[33]; int rssi = 0;
        wifi_ui::proximity_ap(i, ssid, sizeof(ssid), &rssi);
        if (strncmp(ssid, "Astrous", 7) != 0) continue;
        cJSON *ap = cJSON_CreateObject();
        cJSON_AddStringToObject(ap, "ssid", ssid);
        cJSON_AddNumberToObject(ap, "rssi", rssi);
        cJSON_AddItemToArray(aps, ap);
        if (cJSON_GetArraySize(aps) >= 8) break;
    }
    cJSON_AddItemToObject(root, "aps", aps);
    char *js = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (js) {
        chat_ui::send_raw_json(js);
        ESP_LOGI(TAG, "proximity report %s", js);
        cJSON_free(js);
    }
}
}
