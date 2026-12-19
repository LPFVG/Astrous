#include "haptic.h"
#include <atomic>

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace {
constexpr gpio_num_t MOTOR_GPIO = GPIO_NUM_18;  
constexpr uint32_t ON_MS = 180;
constexpr uint32_t OFF_MS = 180;

bool s_active = false;
uint32_t s_pulse_ms = ON_MS;
bool s_on = false;
int s_left = 0;
uint32_t s_next = 0;

std::atomic<bool> s_motor_on{false};
void set_motor(bool on) {
    gpio_set_level(MOTOR_GPIO, on ? 1 : 0);
    s_motor_on.store(on);
}
}  

namespace haptic {

bool motor_on() { return s_motor_on.load(); }

void init() {
    gpio_set_level(MOTOR_GPIO, 0);
    gpio_config_t cfg = {};
    cfg.pin_bit_mask = 1ULL << MOTOR_GPIO;
    cfg.mode = GPIO_MODE_OUTPUT;
    cfg.pull_up_en = GPIO_PULLUP_DISABLE;
    cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    cfg.intr_type = GPIO_INTR_DISABLE;
    if (gpio_config(&cfg) != ESP_OK) {
        ESP_LOGE("HAPTIC", "GPIO18 init failed");
        return;
    }
    set_motor(false);
    ESP_LOGI("HAPTIC", "motor on GPIO18 ready");
}

void alarm(int duration_ms) {
    
    int pulses = (duration_ms + (int)(ON_MS + OFF_MS) - 1) / (int)(ON_MS + OFF_MS);
    if (pulses < 1) pulses = 1;
    s_left = pulses;
    s_pulse_ms = ON_MS;
    s_on = false;
    s_active = true;
    s_next = 0;
}

void click() {
    if (s_active) return;
    s_left = 1;
    s_pulse_ms = 35;
    s_on = false;
    s_active = true;
    s_next = 0;
}

void notice() {
    
    if (s_active && s_pulse_ms>=90) return;
    s_left=2;
    s_pulse_ms=90;
    s_active=true;
    s_next=0;
    set_motor(false);
    s_on=false;
    tick();
}

void stop() {
    s_active = false;
    s_on = false;
    s_left = 0;
    set_motor(false);
}

void tick() {
    if (!s_active) return;
    const uint32_t now = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
    if (s_next && (int32_t)(now - s_next) < 0) return;
    if (s_on) {
        set_motor(false);
        s_on = false;
        --s_left;
        if (s_left <= 0) {
            s_active = false;
            return;
        }
        s_next = now + OFF_MS;
    } else {
        set_motor(true);
        s_on = true;
        s_next = now + s_pulse_ms;
    }
}

}  
