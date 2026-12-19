#include "battery.h"

#include "bsp/esp-bsp.h"
#include "driver/i2c_master.h"
#include "esp_log.h"

namespace {
constexpr const char *TAG = "BAT";
constexpr uint8_t AXP2101_ADDR = 0x34;
constexpr uint8_t REG_BAT_PERCENT = 0xA4;
constexpr uint8_t REG_BAT_VOLT_H = 0x34;
constexpr uint8_t REG_BAT_VOLT_L = 0x35;

i2c_master_dev_handle_t s_dev = nullptr;

bool read_regs(uint8_t reg, uint8_t *buf, size_t n) {
    if (!s_dev) return false;
    return i2c_master_transmit_receive(s_dev, &reg, 1, buf, n, 1000) == ESP_OK;
}
}  

namespace battery {

void init() {
    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    if (!bus) { ESP_LOGE(TAG, "no i2c bus"); return; }
    i2c_device_config_t cfg = {};
    cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    cfg.device_address = AXP2101_ADDR;
    cfg.scl_speed_hz = 100000;
    if (i2c_master_bus_add_device(bus, &cfg, &s_dev) != ESP_OK) {
        ESP_LOGE(TAG, "AXP2101 add failed");
        s_dev = nullptr;
        return;
    }
    ESP_LOGI(TAG, "AXP2101 ready");
}

bool charging() {
    uint8_t status2 = 0;
    if (!read_regs(0x01, &status2, 1)) return false;
    return ((status2 >> 5) & 0x03) == 0x01;
}

int percent() {
    uint8_t p = 0;
    if (read_regs(REG_BAT_PERCENT, &p, 1) && p >= 1 && p <= 100) return p;
    uint8_t v[2] = {};
    if (!read_regs(REG_BAT_VOLT_H, v, 2)) return -1;
    const int mv = ((v[0] & 0x1F) << 8) | v[1];
    if (mv < 2800 || mv > 4500) return -1;
    int pct = (mv - 3300) * 100 / 900;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    return pct;
}

}  
