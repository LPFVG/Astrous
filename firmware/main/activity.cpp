#include "activity.h"

#include <cmath>
#include <cstdio>

#include "esp_log.h"
#include "esp_timer.h"
#include "lvgl.h"

#include "haptic.h"
#include "watch_face.h"
#include "ui_style.h"

namespace {
constexpr int SEDENTARY_MINUTES = 50;

pcf85063a_dev_t *s_rtc = nullptr;
int s_steps = 0;
int s_last_day = -1;
float s_gravity = 1.0f;
float s_filtered = 0.0f;
bool s_armed = true;
uint32_t s_peak_at = 0;
uint32_t s_shake_until = 0;
uint32_t s_last_step = 0;
uint32_t s_last_move = 0;
bool s_alert = false;
lv_obj_t *s_alert_obj = nullptr;

int day_key(const pcf85063a_datetime_t &d) {
    return (int)d.year * 1000 + (int)d.month * 40 + (int)d.day;
}

void close_alert() {
    haptic::stop();
    if (s_alert_obj) { lv_obj_delete(s_alert_obj); s_alert_obj = nullptr; }
    s_alert = false;
    s_last_move = (uint32_t)(esp_timer_get_time() / 1000);
}

void show_alert() {
    if (s_alert) return;
    s_alert = true;
    haptic::alarm(5000);
    s_alert_obj = ui::page(close_alert);
    ui::emblem(s_alert_obj,LV_SYMBOL_UP);
    ui::line(s_alert_obj,"起身走一走",20,245,370,ui::title());
    ui::line(s_alert_obj,"已经坐了 50 分钟",20,302,370,ui::body(),ui::MUTED);
    ui::button(s_alert_obj,55,385,300,68,"知道了",ui::go_back);
}
}  

namespace activity {

void init(pcf85063a_dev_t *rtc) {
    s_rtc = rtc;
    s_last_move = (uint32_t)(esp_timer_get_time() / 1000);
    watchface::set_steps(0);
}

void sample(float ax, float ay, float az) {
    const float mag = sqrtf(ax * ax + ay * ay + az * az);
    s_gravity += (mag - s_gravity) * 0.08f;
    const float dyn = mag - s_gravity;
    const uint32_t ms = (uint32_t)(esp_timer_get_time() / 1000);
    if (fabsf(dyn) > 0.035f) s_last_move = ms;

    
    
    if (fabsf(dyn) > 0.65f) {
        s_shake_until = ms + 1200;
        s_armed = false;
        s_filtered = 0.0f;
        return;
    }
    if ((int32_t)(s_shake_until - ms) > 0) {
        s_armed = false;
        s_filtered = 0.0f;
        return;
    }

    
    
    s_filtered += (dyn - s_filtered) * 0.18f;
    if (s_armed && s_filtered > 0.18f) {
        s_armed = false;
        s_peak_at = ms;
    } else if (!s_armed && s_filtered < 0.05f) {
        const uint32_t dt = ms - s_peak_at;
        if (dt >= 140 && dt <= 650 && ms - s_last_step > 300) {
            s_last_step = ms;
            ++s_steps;
            watchface::set_steps(s_steps);
        }
        s_armed = true;
    }
}

void tick() {
    if (s_rtc) {
        pcf85063a_datetime_t d = {};
        if (pcf85063a_get_time_date(s_rtc, &d) == ESP_OK) {
            const int day = day_key(d);
            if (s_last_day >= 0 && day != s_last_day) {
                s_steps = 0;
                watchface::set_steps(0);
            }
            s_last_day = day;
        }
    }
    const uint32_t ms = (uint32_t)(esp_timer_get_time() / 1000);
    if (!s_alert && ms - s_last_move > (uint32_t)SEDENTARY_MINUTES * 60u * 1000u) {
        show_alert();
    }
}

int steps() { return s_steps; }

int sedentary_minutes() {
    const uint32_t ms = (uint32_t)(esp_timer_get_time() / 1000);
    return (int)((ms - s_last_move) / 60000u);
}

bool is_busy() { return s_alert; }

}  
