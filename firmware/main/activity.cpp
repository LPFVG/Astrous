#include "activity.h"

#include <atomic>
#include "step_detector.h"
#include "nvs.h"
#ifdef ESP_PLATFORM
#include "esp_system.h"
#endif

#include "esp_log.h"
#include "esp_timer.h"
#include "lvgl.h"

#include "haptic.h"
#include "watch_face.h"
#include "ui_style.h"

namespace {
constexpr int SEDENTARY_MINUTES = 50;

pcf85063a_dev_t *s_rtc = nullptr;

activity::StepDetector s_detector;
std::atomic<unsigned> s_pending{0};
std::atomic<bool> s_reset_detector{false};
uint32_t s_day=0, s_steps=0, s_saved=0;
uint32_t s_last_move=0, s_last_save=0;
bool s_alert = false;
lv_obj_t *s_alert_obj = nullptr;

uint32_t millis_now() { return uint32_t(esp_timer_get_time()/1000); }

uint32_t today() {
    pcf85063a_datetime_t d{};
    if (!s_rtc || pcf85063a_get_time_date(s_rtc,&d)!=ESP_OK ||
        d.year<2020 || d.year>2069 || d.month<1 || d.month>12 || d.day<1) return 0;
    static constexpr int days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    if (d.day>days[d.month-1]+(d.month==2 && d.year%4==0)) return 0;
    return d.year*10000u+d.month*100u+d.day;
}


uint32_t load_steps(uint32_t day) {
    nvs_handle_t handle;
    if (nvs_open("activity",NVS_READONLY,&handle)!=ESP_OK) return 0;
    uint64_t record=0;
    const bool found=nvs_get_u64(handle,"daily",&record)==ESP_OK;
    nvs_close(handle);
    if (!found || uint32_t(record>>32)!=day || uint32_t(record)>400000) return 0;
    return uint32_t(record);
}

void save_steps(uint32_t now,uint32_t count) {
    s_last_save=now;
    nvs_handle_t handle;
    esp_err_t err=nvs_open("activity",NVS_READWRITE,&handle);
    if (err==ESP_OK) {
        err=nvs_set_u64(handle,"daily",(uint64_t(s_day)<<32)|count);
        if (err==ESP_OK) err=nvs_commit(handle);
        nvs_close(handle);
    }
    if (err==ESP_OK) {
        s_saved=count;
        ESP_LOGI("STEPS","Saved %lu steps",(unsigned long)count);
    }
    else ESP_LOGW("STEPS","Checkpoint failed (%d), retrying",int(err));
}



std::atomic_flag s_updating=ATOMIC_FLAG_INIT;
void collect(bool shutdown) {
    const uint32_t day=shutdown ? 0 : today();
    if (s_updating.test_and_set()) return;
    const uint32_t now=millis_now();
    if (shutdown) {
        const uint32_t total=s_steps+s_pending.load();
        if (s_day && total!=s_saved) save_steps(now,total);
        s_updating.clear();
        return;
    }
    const unsigned added=s_pending.exchange(0);
    if (added) {
        s_steps+=added;
        s_last_move=now;
    }
    if (day && !s_day) {
        
        s_day=day;
        s_saved=load_steps(day);
        s_steps+=s_saved;
        ESP_LOGI("STEPS","Date %lu, restored %lu steps",(unsigned long)s_day,(unsigned long)s_saved);
    } else if (day && day!=s_day) {
        s_day=day;
        s_steps=s_saved=load_steps(day);
        s_reset_detector.store(true);
    }
    
    const uint32_t elapsed=now-s_last_save;
    if (s_day && s_steps!=s_saved && elapsed>=5000 &&
        (s_steps-s_saved>=64 || now-s_last_move>=5000 || elapsed>=60000))
        save_steps(now,s_steps);
    s_updating.clear();
}

void close_alert() {
    haptic::stop();
    if (s_alert_obj) { lv_obj_delete(s_alert_obj); s_alert_obj = nullptr; }
    s_alert = false;
    s_last_move=millis_now();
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
    s_rtc=rtc;
    s_detector=StepDetector{};
    s_pending.store(0);
    s_reset_detector.store(false);
    s_steps=s_saved=s_day=0;
    s_last_move=s_last_save=millis_now();
    collect(false);
    watchface::set_steps(s_steps);
#ifdef ESP_PLATFORM
    if (esp_register_shutdown_handler([]{collect(true);})!=ESP_OK)
        ESP_LOGW("STEPS","No shutdown handler slot");
#endif
}

void sample(float ax,float ay,float az) {
    if (s_reset_detector.exchange(false)) s_detector=StepDetector{};
    const int count=s_detector.sample(millis_now(),ax,ay,az);
    if (count) s_pending.fetch_add(count);
}

void tick() {
    const auto before=s_steps;
    collect(false);
    if (before!=s_steps) {
        watchface::set_steps(s_steps);
        if (s_alert && s_steps>before && ui::front(s_alert_obj)) close_alert();
    }
    if (!s_alert && millis_now()-s_last_move>=SEDENTARY_MINUTES*60000u)
        show_alert();
}

int steps() { return s_steps; }

int sedentary_minutes() {
    return int((millis_now()-s_last_move)/60000u);
}

bool is_busy() { return s_alert; }

}  
