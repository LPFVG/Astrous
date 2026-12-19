#include "ble_mouse.h"

#include <cstdint>

#include "esp_hid_gap.h"
#include "esp_hidd.h"
#include "esp_log.h"
#include "esp_bt.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "esp_nimble_hci.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace {
constexpr const char *TAG = "BLEMOUSE";

const unsigned char kMouseReportMap[] = {
    0x05, 0x01, 0x09, 0x02, 0xa1, 0x01,
    0x09, 0x01, 0xa1, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01,
    0x95, 0x03, 0x75, 0x01, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x05, 0x81, 0x03,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38,
    0x15, 0x81, 0x25, 0x7f, 0x75, 0x08, 0x95, 0x03, 0x81, 0x06,
    0xc0, 0xc0,
};

esp_hid_raw_report_map_t s_report_maps[] = {
    {.data = kMouseReportMap, .len = sizeof(kMouseReportMap)},
};
esp_hid_device_config_t s_config = {
    .vendor_id = 0x16C0,
    .product_id = 0x05DF,
    .version = 0x0100,
    .device_name = "Astrous Mouse",
    .manufacturer_name = "Astrous",
    .serial_number = "CE-206",
    .report_maps = s_report_maps,
    .report_maps_len = 1,
};
esp_hidd_dev_t *s_dev = nullptr;
bool s_host_started = false;

void nimble_host_task(void *) {
    ESP_LOGI(TAG, "nimble host task start");
    nimble_port_run();
    ESP_LOGW(TAG, "nimble host task returned");
    vTaskDelete(nullptr);
}
volatile bool s_connected = false;
volatile bool s_advertising = false;
bool s_low_power = false;

void hid_event(void *, esp_event_base_t, int32_t id, void *) {
    const esp_hidd_event_t ev = (esp_hidd_event_t)id;
    switch (ev) {
        case ESP_HIDD_START_EVENT: {
            ESP_LOGI(TAG, "HID started");
            const int rc = esp_hid_ble_gap_adv_start();
            s_advertising = (rc == 0);
            ESP_LOGI(TAG, "advertising rc=%d", rc);
            break;
        }
        case ESP_HIDD_CONNECT_EVENT:
            s_connected = true;
            s_advertising = false;
            ESP_LOGI(TAG, "PC connected");
            break;
        case ESP_HIDD_DISCONNECT_EVENT:
            s_connected = false;
            ESP_LOGI(TAG, "PC disconnected");
            if (!s_low_power) esp_hid_ble_gap_adv_start();
            break;
        default:
            break;
    }
}

void send_report(uint8_t buttons, int8_t x, int8_t y, int8_t wheel) {
    if (!s_dev || !s_connected) return;
    uint8_t b[4] = {buttons, (uint8_t)x, (uint8_t)y, (uint8_t)wheel};
    esp_hidd_dev_input_set(s_dev, 0, 0, b, sizeof(b));
}
}  

extern "C" void ble_hid_task_start_up(void) {}
extern "C" void ble_hid_task_shut_down(void) {}

namespace ble_mouse {

void init() {
    ESP_LOGI(TAG, "init enter");
    esp_err_t err = esp_hid_gap_init(HIDD_BLE_MODE);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "gap init failed: %s", esp_err_to_name(err));
        return;
    }
    err = esp_hid_ble_gap_adv_init(ESP_HID_APPEARANCE_MOUSE, s_config.device_name);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "adv init failed: %s", esp_err_to_name(err));
        return;
    }
    err = esp_hidd_dev_init(&s_config, ESP_HID_TRANSPORT_BLE, hid_event, &s_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "hidd init failed: %s", esp_err_to_name(err));
        s_dev = nullptr;
        return;
    }
    BaseType_t ok = xTaskCreatePinnedToCore(nimble_host_task, "nimble_host", 3072,
                                            nullptr, configMAX_PRIORITIES - 4, nullptr, 1);
    if (ok != pdPASS) {
        ESP_LOGE(TAG, "nimble host task create failed");
        return;
    }
    s_host_started = true;
    ESP_LOGI(TAG, "BLE mouse ready");
}

void stop() {
    if (s_dev) {
        esp_hidd_dev_deinit(s_dev);
        s_dev = nullptr;
    }
    s_connected = false;
    s_low_power = false;
    if (s_host_started) {
        nimble_port_stop();
        s_host_started = false;
    }
    s_advertising = false;
    nimble_port_deinit();
    ESP_LOGI(TAG, "BLE mouse stopped");
}

bool connected() { return s_connected; }
bool advertising() { return s_advertising; }

void move(int dx, int dy, int wheel) {
    if (!s_connected) return;
    int x = dx, y = dy;
    if (x > 127) x = 127;
    if (x < -127) x = -127;
    if (y > 127) y = 127;
    if (y < -127) y = -127;
    send_report(0, (int8_t)x, (int8_t)y, (int8_t)wheel);
}

void click(int button) {
    const uint8_t b = (button == 2) ? 0x02 : 0x01;
    send_report(b, 0, 0, 0);
    send_report(0, 0, 0, 0);
}

void low_power(bool on) {
    s_low_power = on;
    if (!on && !s_connected) esp_hid_ble_gap_adv_start();
}

}  
