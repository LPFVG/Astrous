#include <algorithm>
#include <cmath>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "bsp/esp-bsp.h"
#include "bsp/touch.h"
#include "esp_lcd_touch.h"
#include "esp_lcd_panel_io.h"
#include "driver/i2c_master.h"
#include "bsp/display.h"
#include "esp_lvgl_port.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_pm.h"


#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "pcf85063a.h"
#include "qmi8658.h"

#include "eye_ui.h"
#include "anima_ui.h"
#include "v52_face.h"
#include "watch_face.h"
#include "wifi_ui.h"
#include "chat_ui.h"
#include "time_tools.h"
#include "battery.h"
#include "activity.h"
#include "assistant.h"
#include "haptic.h"
#include "ble_mouse.h"
#include "ble_phone.h"
#include "relay_ui.h"
#include "messages_ui.h"
#include "cJSON.h"
#include "nvs.h"
#include <string>
#include "script_ui.h"
#include "proximity.h"
#include "settings_ui.h"
#include "ui_style.h"
#include "nvs_flash.h"
#include "voice_ui.h"

extern "C" const lv_font_t cjk24;

static const char *TAG = "CYBER";

static qmi8658_dev_t s_imu;
static pcf85063a_dev_t s_rtc;
static bool s_imu_ok = false;
static bool s_rtc_ok = false;
static volatile uint32_t s_panel_refresh = 0;
static volatile uint64_t s_refr_start = 0;
static volatile uint64_t s_flush_start = 0;
static volatile uint64_t s_refr_us = 0;
static volatile uint64_t s_flush_us = 0;

struct ImuFrame { float ax,ay,az,gx,gy,gz; };
static portMUX_TYPE s_imu_lock = portMUX_INITIALIZER_UNLOCKED;
static ImuFrame s_frame{};
static bool s_imu_fresh=false;
static std::atomic<bool> s_aod_active{false};
static lv_timer_t *s_display_timer = nullptr;
static bool s_notice_wake = false;



static bool configure_imu(bool low) {
    const auto rate=low ? QMI8658_ACCEL_ODR_LOWPOWER_21HZ : QMI8658_ACCEL_ODR_500HZ;
    const uint8_t flags=QMI8658_ENABLE_ACCEL | (low ? 0 : QMI8658_ENABLE_GYRO);
    return qmi8658_enable_sensors(&s_imu,QMI8658_DISABLE_ALL)==ESP_OK &&
           qmi8658_set_accel_odr(&s_imu,rate)==ESP_OK &&
           qmi8658_enable_sensors(&s_imu,flags)==ESP_OK;
}

static void imu_task(void *) {
    bool low=false,configured=true;
    unsigned samples=0,errors=0;
    TickType_t next=xTaskGetTickCount();
    while (true) {
        const bool aod=s_aod_active.load();
        if (!configured || aod!=low) {
            configured=configure_imu(aod);
            if (!configured) {
                ESP_LOGW("STEPS","IMU mode change failed, retrying");
                vTaskDelay(pdMS_TO_TICKS(250));
                next=xTaskGetTickCount();
                continue;
            }
            low=aod;
            samples=errors=0;
            next=xTaskGetTickCount();
            
            vTaskDelayUntil(&next,pdMS_TO_TICKS(low ? 48 : 33));
        }
        qmi8658_data_t d{};
        const esp_err_t result=low ?
            qmi8658_read_accel(&s_imu,&d.accelX,&d.accelY,&d.accelZ) :
            qmi8658_read_sensor_data(&s_imu,&d);
        if (result==ESP_OK) {
            const ImuFrame f{d.accelX*.001f,d.accelY*.001f,d.accelZ*.001f,d.gyroX,d.gyroY,d.gyroZ};
            
            if (!haptic::motor_on()) activity::sample(f.ax,f.ay,f.az);
            anima_ui::sample_motion(f.ax,f.ay,f.az,low?-1.f:std::max({fabsf(d.gyroX),fabsf(d.gyroY),fabsf(d.gyroZ)}));
            if (!low) {
                portENTER_CRITICAL(&s_imu_lock);
                s_frame=f;
                s_imu_fresh=true;
                portEXIT_CRITICAL(&s_imu_lock);
            }
            errors=0;
            if (++samples==32) {
                ESP_LOGI("STEPS","%s: 32 samples, |a|=%.2f g",low ? "AOD" : "active",
                         sqrtf(f.ax*f.ax+f.ay*f.ay+f.az*f.az));
            }
        } else if (++errors==5) {
            configured=false;
            ESP_LOGW("STEPS","IMU reads interrupted, restoring mode");
        }
        if (!xTaskDelayUntil(&next,pdMS_TO_TICKS(low ? 48 : 33))) next=xTaskGetTickCount();
    }
}

static bool s_mouse_mode = false;
static bool s_phone_mode = false;
static bool s_clock_valid = false;
static int s_clock_sec = 0;
static uint32_t s_clock_ms = 0;

static bool dial_covered() {
    return ui::covered();
}

static void clock_cb(lv_timer_t *) {
    if (!s_rtc_ok) return;
    
    
    if (dial_covered()) return;
    pcf85063a_datetime_t dt = {};
    if (pcf85063a_get_time_date(&s_rtc, &dt) != ESP_OK) return;
    char hhmm[8];
    std::snprintf(hhmm, sizeof(hhmm), "%02u:%02u", (unsigned)dt.hour, (unsigned)dt.min);
    
    
    const uint32_t now=lv_tick_get();
    const uint32_t elapsed=now-s_clock_ms;
    if (!s_clock_valid || (s_clock_sec+elapsed/1000)%60!=dt.sec) {
        s_clock_ms=now;
        s_clock_valid=true;
    } else {
        s_clock_ms=now-elapsed%1000;
    }
    s_clock_sec=dt.sec;
    watchface::set_time(dt.hour,dt.min,dt.sec+(now-s_clock_ms)*.001f);
    eyeui::set_clock_text(hhmm);
}

static void imu_cb(lv_timer_t *) {
    
    
    if (s_aod_active && s_display_timer &&
        (dial_covered() || eyeui::state() == eyeui::ST_LISTEN || chat_ui::is_busy())) {
        lv_timer_ready(s_display_timer);
    }
    portENTER_CRITICAL(&s_imu_lock);
    const bool fresh=s_imu_fresh;
    const ImuFrame f=s_frame;
    s_imu_fresh=false;
    portEXIT_CRITICAL(&s_imu_lock);
    if (fresh && !s_aod_active) eyeui::imu_sample(f.ax,f.ay,f.az,f.gx,f.gy,f.gz);
}

static lv_obj_t *s_mouse_layer = nullptr;
static void apply_mouse_resources(bool on);
static void set_phone_mode(bool on);


static void set_power_mode(bool aod) {
    
    
    esp_wifi_set_ps(WIFI_PS_NONE);  
    esp_pm_config_t cfg = {};
    cfg.max_freq_mhz = aod ? 80 : 240;
    cfg.min_freq_mhz = 80;
    cfg.light_sleep_enable = false;  
    esp_pm_configure(&cfg);
}

static void display_cb(lv_timer_t *) {
    static bool aod = false;
    static bool target_aod = false;
    static int phase = 0;   
    static uint32_t phase_at = 0;
    static int shift_idx = 0;
    static uint32_t shift_at = 0;
    static lv_obj_t *black = nullptr;

    if (!black) {
        black = lv_obj_create(lv_layer_top());
        lv_obj_remove_style_all(black);
        lv_obj_set_size(black, 410, 502);
        lv_obj_set_pos(black, 0, 0);
        lv_obj_set_style_bg_color(black, lv_color_hex(0x000000), 0);
        lv_obj_set_style_bg_opa(black, 0, 0);
        lv_obj_clear_flag(black, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(black, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(black, LV_OBJ_FLAG_HIDDEN);
    }

    if (s_notice_wake) {
        
        
        s_notice_wake=false;
        phase=0;
        lv_obj_add_flag(black,LV_OBJ_FLAG_HIDDEN);
        if (aod) {
            aod=false;
            s_aod_active=false;
            set_power_mode(false);
            watchface::set_aod(false);
            eyeui::set_eye_alpha(255);
        }
        bsp_display_brightness_set(settings_ui::brightness());
    }
    const bool want_aod = eyeui::state()==eyeui::ST_IDLE && !dial_covered() && !chat_ui::is_busy();
    if (phase == 0 && want_aod != aod) {
        target_aod = want_aod;
        phase = 1;
        phase_at = lv_tick_get();
        lv_obj_clear_flag(black, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_bg_opa(black, 0, 0);
    }

    if (phase == 1) {
        const uint32_t dt = lv_tick_get() - phase_at;
        if (target_aod) eyeui::set_paused(true);
        const int op = dt >= 120 ? 255 : (int)(dt * 255 / 120);
        lv_obj_set_style_bg_opa(black, (lv_opa_t)op, 0);
        if (dt >= 120) {
            aod = target_aod;
            s_aod_active = aod;
            set_power_mode(aod);
            if (!aod) clock_cb(nullptr);
            watchface::set_aod(aod);
            eyeui::set_paused(aod || dial_covered());
            eyeui::set_eye_alpha(aod ? 0 : 255);
            bsp_display_brightness_set(aod ? 18 : settings_ui::brightness());
            shift_at = lv_tick_get();
            phase = 2;
            phase_at = lv_tick_get();
        }
    } else if (phase == 2) {
        const uint32_t dt = lv_tick_get() - phase_at;
        const int op = dt >= 180 ? 0 : 255 - (int)(dt * 255 / 180);
        lv_obj_set_style_bg_opa(black, (lv_opa_t)op, 0);
        if (dt >= 180) {
            lv_obj_add_flag(black, LV_OBJ_FLAG_HIDDEN);
            phase = 0;
        }
    }

    static uint32_t applied_display_ms = 20;
    const uint32_t want_ms = (phase == 0 && aod) ? 60000u : 20u;
    if (s_display_timer && applied_display_ms != want_ms) {
        applied_display_ms = want_ms;
        lv_timer_set_period(s_display_timer, want_ms);
    }

    if (phase == 0 && aod && lv_tick_get() - shift_at > 60000) {
        shift_at = lv_tick_get();
        static const int off[5][2] = {{0,0},{2,1},{-1,2},{-2,-1},{1,-2}};
        shift_idx = (shift_idx + 1) % 5;
        watchface::aod_shift(off[shift_idx][0],off[shift_idx][1]);
        
    }
}

static void set_mouse_mode(bool on) {
    ESP_LOGI("MOUSE", "set_mouse_mode=%d", on);
    s_mouse_mode = on;
    apply_mouse_resources(on);
    if (s_mouse_layer) {
        lv_obj_delete(s_mouse_layer);
        s_mouse_layer = nullptr;
    }
    if (!on) return;
    s_mouse_layer=ui::page([]{set_mouse_mode(false);});
    ui::header(s_mouse_layer,"触控板");
    auto pad=ui::box(s_mouse_layer,21,100,257,330,ui::PAPER,32);
    ui::line(pad,"滑动移动指针",0,149,257,ui::body(),ui::MUTED);
    for (int i=0;i<2;i++) {
        ui::button(s_mouse_layer,288,100+170*i,100,160,i ? "右键" : "左键",[](lv_event_t *e) {
            ble_mouse::click((intptr_t)lv_event_get_user_data(e));
            haptic::click();
        },ui::NAVY,ui::CREAM,ui::body(),i+1);
    }
}

static void apply_mouse_resources(bool on) {
    ESP_LOGI("MOUSE", "apply_resources=%d voice=%d", on, voice_ui::is_running());
    if (on) {
        if (voice_ui::is_running()) voice_ui::stop();
        esp_wifi_stop();
        ble_mouse::init();
        esp_wifi_start();
    } else {
        ble_mouse::stop();
        esp_wifi_start();
        voice_ui::init();
    }
}



static void script_hw_cb(const char *line) {
    if (!line) return;
    if (s_phone_mode && (!strncmp(line,"wifi ",5) || !strncmp(line,"voice ",6))) return;
    if (strcmp(line, "wifi off") == 0) { wifi_ui::set_enabled(false); }
    else if (strcmp(line, "wifi on") == 0) { wifi_ui::set_enabled(true); }
    else if (strcmp(line, "ble off") == 0) { if (s_phone_mode) set_phone_mode(false); }
    else if (strcmp(line, "ble on") == 0) { if (!s_phone_mode) set_phone_mode(true); }
    else if (strcmp(line, "voice off") == 0) { if (voice_ui::is_running()) voice_ui::stop(); }
    else if (strcmp(line, "voice on") == 0) { if (!voice_ui::is_running() && !s_phone_mode) voice_ui::init(); }
    else if (strcmp(line, "screen off") == 0) { bsp_display_backlight_off(); }
    else if (strcmp(line, "screen on") == 0) { bsp_display_backlight_on(); }
    else if (strncmp(line, "brightness ", 11) == 0) {
        int v = atoi(line + 11); if (v < 0) v = 0; if (v > 100) v = 100;
        settings_ui::set_brightness(v);
    } else if (strcmp(line, "reboot") == 0) { esp_restart(); }
}



enum class Radio { Starting, Ready, Failed, Stopping, Closed, StopFailed };
static std::atomic<Radio> s_radio{Radio::Closed};
static bool s_exit_requested, s_restore_wifi, s_launch_failed;
static uint32_t s_radio_at, s_generation, s_hello_at;
static std::string incoming;
static bool handshake=false,server_online=false,discard_line=false;
static lv_timer_t *s_phone_poll=nullptr;


static int relay_preference() {
    int32_t value=1;
    nvs_handle_t h;
    if (nvs_open("ui",NVS_READONLY,&h)==ESP_OK) {
        if (nvs_get_i32(h,"relay",&value)!=ESP_OK) value=1;
        nvs_close(h);
    }
    return value;
}
static void remember_relay(int value) {
    nvs_handle_t h;
    if (nvs_open("ui",NVS_READWRITE,&h)==ESP_OK) {
        if (nvs_set_i32(h,"relay",value)==ESP_OK) nvs_commit(h);
        nvs_close(h);
    }
}
static void radio_worker(void *) {
    if (s_radio==Radio::Starting) {
        chat_ui::direct_socket(false);
        wifi_ui::release_driver();
        s_radio=ble_phone::init() ? Radio::Ready : Radio::Failed;
    } else if (ble_phone::stop()) {
        wifi_ui::restore_driver();
        s_radio=Radio::Closed;
    } else s_radio=Radio::StopFailed;
    vTaskDelete(nullptr);
}
static void launch_radio(Radio op) {
    s_radio=op;
    s_radio_at=lv_tick_get();
    s_launch_failed=xTaskCreate(radio_worker,"radio",6144,nullptr,4,nullptr)!=pdPASS;
    if (s_launch_failed) s_radio=op==Radio::Starting ? Radio::Failed : Radio::StopFailed;
}
static void reset_session() {
    anima_ui::enable(false);
    handshake=server_online=discard_line=false;
    incoming.clear();
    chat_ui::relay_online(false);
    s_hello_at=lv_tick_get()-2000;
}
static void phone_frame(const char *line) {
    cJSON *frame=cJSON_Parse(line);
    if (!frame) return;
    auto field=[&](const char *key){return cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(frame,key));};
    const char *type=field("type");
    if (type && !strcmp(type,"link")) {
        handshake=true;
        server_online=cJSON_IsTrue(cJSON_GetObjectItem(frame,"online"));
        chat_ui::relay_online(server_online);
        if (!server_online) anima_ui::enable(false);
        ESP_LOGI("PHONE","secure link ready, server online=%d",server_online);
    } else if (handshake && server_online && type && !strcmp(type,"aw_link")) {
        anima_ui::enable(cJSON_IsTrue(cJSON_GetObjectItem(frame,"on")),
                         cJSON_IsTrue(cJSON_GetObjectItem(frame,"v2")));
    } else if (handshake && server_online && type && !strcmp(type,"aw_mode")) {
        anima_ui::sync_mode(frame);
    } else if (handshake && server_online && type && !strcmp(type,"aw_act")) {
        anima_ui::receive(frame);
    } else if (handshake && server_online && type && (!strcmp(type,"aw_story") || !strcmp(type,"aw_failed"))) {
        anima_ui::story(frame);
    } else if (handshake && type && !strcmp(type,"notice")) {
        auto id=cJSON_GetObjectItemCaseSensitive(frame,"ongoing");
        messages_ui::post(field("app"),field("title"),field("text"),field("time"),
                          cJSON_IsNumber(id) ? id->valueint : 0,
                          cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(frame,"refresh")));
    } else if (handshake && type) {
        chat_ui::receive_relay(frame);
    }
    cJSON_Delete(frame);
}
static void drain_phone() {
    char msg[512];
    for (int i=0;i<4 && ble_phone::poll(msg,sizeof(msg));i++) {
        for (const char *p=msg;*p;p++) {
            if (*p=='\n') {
                if (!discard_line && !incoming.empty()) phone_frame(incoming.c_str());
                incoming.clear();
                discard_line=false;
            } else if (incoming.size()>=65535) discard_line=true;
            else if (!discard_line) incoming.push_back(*p);
        }
    }
}
static void phone_poll_cb(lv_timer_t *) {
    const auto state=s_radio.load();
    if (state==Radio::Closed) {
        ESP_LOGI("PHONE","relay stopped");
        lv_timer_delete(s_phone_poll);
        s_phone_poll=nullptr;
        s_phone_mode=false;
        reset_session();
        chat_ui::route_phone(false);
        if (s_restore_wifi) wifi_ui::set_enabled(true);
        chat_ui::direct_socket(true);
        relay_ui::update(false,"已关闭","开启后，手表通过手机连接服务器。语音仍在手表上唤醒。");
        return;
    }
    if (state==Radio::Starting || state==Radio::Stopping) {
        if (lv_tick_elaps(s_radio_at)>10000) relay_ui::update(true,"切换超时","请检查无线模块状态。");
        return;
    }
    if (s_exit_requested) {
        s_exit_requested=false;
        relay_ui::pairing(-1);
        reset_session();
        if (state==Radio::Failed && s_launch_failed) s_radio=Radio::Closed;
        else launch_radio(Radio::Stopping);
        return;
    }
    if (state==Radio::StopFailed) {
        relay_ui::update(true,"退出失败","请再次关闭中继。");
        return;
    }
    if (s_generation!=ble_phone::generation()) {
        s_generation=ble_phone::generation();
        char discarded[512];
        while (ble_phone::poll(discarded,sizeof(discarded))) {}
        reset_session();
    }
    relay_ui::pairing(ble_phone::pairing_code());
    if (state==Radio::Failed || ble_phone::link()==ble_phone::Link::Failed) {
        relay_ui::update(true,"蓝牙不可用",s_launch_failed ? "无线任务内存不足" : ble_phone::failure());
    } else if (ble_phone::link()==ble_phone::Link::Starting) {
        if (lv_tick_elaps(s_radio_at)>8000) relay_ui::update(true,"启动超时","蓝牙未开始广播，请关闭后重试。");
    } else if (ble_phone::connected()) {
        if (!handshake && lv_tick_elaps(s_hello_at)>=1500) {
            s_hello_at=lv_tick_get();
            ble_phone::send_text(R"({"type":"hello","v":1})");
        }
        ble_phone::pump();
        drain_phone();
        if (handshake && server_online) anima_ui::tick();
        if (server_online) relay_ui::update(true,"中继在线","语音和对话由手机转发。\n返回表盘后继续运行。",true);
        else relay_ui::update(true,"手机已连接",handshake ? "正在连接服务器，仍可接收通知。" : "正在与手机同步。");
    } else if (ble_phone::link()==ble_phone::Link::Subscribing) {
        relay_ui::update(true,"正在配对","请在手机和手表上核对配对码。");
    } else {
        relay_ui::update(true,"可被发现","打开 Astrous Phone，\n在设备连接中点扫描手表。");
    }
}
static void set_phone_mode(bool on) {
    if (on==s_phone_mode) return;
    if (on && (chat_ui::is_busy() || eyeui::state()==eyeui::ST_LISTEN)) {
        relay_ui::update(false,"对话进行中","请在当前对话结束后开启中继。");
        return;
    }
    if (on) {
        s_phone_mode=true;
        s_exit_requested=false;
        if (!chat_ui::relaying()) {
            s_restore_wifi=wifi_ui::is_enabled();
            remember_relay(s_restore_wifi ? 1 : 2);
        }
        relay_ui::update(true,"正在启动","正在准备蓝牙，请稍候。");
        chat_ui::route_phone(true);
        if (wifi_ui::is_enabled()) wifi_ui::set_enabled(false);
        s_phone_poll=lv_timer_create(phone_poll_cb,20,nullptr);
        launch_radio(Radio::Starting);
    } else if (s_radio!=Radio::Stopping) {
        remember_relay(0);
        s_exit_requested=true;
        relay_ui::update(true,"正在退出","正在恢复原来的连接设置。");
    }
}

static bool palm_cover_detected() {
    esp_lcd_touch_handle_t tp = bsp_touch_get_handle();
    if (!tp) {
        ESP_LOGI("PALM", "no touch handle");
        return false;
    }
    uint8_t count = 0;
    uint8_t weight = 0;
    const esp_err_t err = esp_lcd_panel_io_rx_param(tp->io, 0x02, &count, 1);
    esp_lcd_panel_io_rx_param(tp->io, 0x07, &weight, 1);
    ESP_LOGI("PALM", "tp=%p err=%d count=%u weight=%u", tp, (int)err, count, weight);
    return err == ESP_OK && (count >= 2 || weight >= 80);
}


static void touch_cb(lv_timer_t *) {
    lv_indev_t *indev = bsp_display_get_input_dev();
    if (!indev) return;
    lv_point_t p = {};
    lv_indev_get_point(indev, &p);
    static bool prev_pressed = false;
    static int last_x = 0, last_y = 0;
    static bool drag=false;
    const bool pressed=lv_indev_get_state(indev)==LV_INDEV_STATE_PRESSED;
    if (pressed && !prev_pressed) {
        last_x=p.x;
        last_y=p.y;
        drag=ui::front(s_mouse_layer) && p.x<280 && p.y>=100 && p.y<=430;
        if (!dial_covered() && palm_cover_detected()) {
            eyeui::set_state(eyeui::ST_IDLE);
            haptic::click();
            lv_indev_wait_release(indev);
            prev_pressed=true;
            return;
        }
        if (!dial_covered() && !chat_ui::is_busy()) eyeui::set_state(eyeui::ST_ARMED);
        if (s_display_timer) lv_timer_ready(s_display_timer);
    }
    if (pressed && drag && ui::front(s_mouse_layer)) {
        if (p.x!=last_x || p.y!=last_y) ble_mouse::move(p.x-last_x,p.y-last_y);
        last_x=p.x;
        last_y=p.y;
    } else if (pressed && !dial_covered() && !chat_ui::is_busy()) {
        eyeui::look_at(p.x,p.y);
        eyeui::note_touch();
    }
    prev_pressed=pressed;
}

extern "C" void app_main(void) {
    ESP_LOGI(TAG, "starting Astrous on official BSP pipeline");
    esp_err_t nvs_err = nvs_flash_init();
    if (nvs_err == ESP_ERR_NVS_NO_FREE_PAGES || nvs_err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    set_power_mode(false);
    bsp_display_cfg_t display_cfg = {
        .lvgl_port_cfg = ESP_LVGL_PORT_INIT_CONFIG(),
        .buffer_size = BSP_LCD_DRAW_BUFF_SIZE,
        .double_buffer = 1,
        .flags = {
            .buff_dma = true,
            .buff_spiram = false,
        },
    };
    lv_display_t *disp = bsp_display_start_with_config(&display_cfg);
    if (!disp) {
        ESP_LOGE(TAG, "display start failed");
        return;
    }
    if (lv_indev_t *indev = bsp_display_get_input_dev()) {
        lv_indev_set_long_press_time(indev,800);
        lv_indev_set_long_press_repeat_time(indev,120);
    }
    lv_display_add_event_cb(disp, [](lv_event_t *) {
        s_refr_start = esp_timer_get_time();
    }, LV_EVENT_REFR_START, nullptr);
    lv_display_add_event_cb(disp, [](lv_event_t *) {
        s_refr_us += (uint32_t)(esp_timer_get_time() - s_refr_start);
        ++s_panel_refresh;
    }, LV_EVENT_REFR_READY, nullptr);
    lv_display_add_event_cb(disp, [](lv_event_t *) {
        s_flush_start = esp_timer_get_time();
    }, LV_EVENT_FLUSH_START, nullptr);
    lv_display_add_event_cb(disp, [](lv_event_t *) {
        s_flush_us += (uint32_t)(esp_timer_get_time() - s_flush_start);
    }, LV_EVENT_FLUSH_FINISH, nullptr);

    
    bsp_display_brightness_set(100);

    const i2c_master_bus_handle_t bus = bsp_i2c_get_handle();

    if (bus) {
        if (qmi8658_init(&s_imu, bus, QMI8658_ADDRESS_HIGH) == ESP_OK) {
            qmi8658_set_accel_range(&s_imu, QMI8658_ACCEL_RANGE_8G);
            qmi8658_set_accel_odr(&s_imu, QMI8658_ACCEL_ODR_500HZ);
            qmi8658_set_accel_unit_mps2(&s_imu, false);  
            qmi8658_write_register(&s_imu, QMI8658_CTRL5, 0x03);
            s_imu_ok = true;
            ESP_LOGI(TAG, "QMI8658 ready");
        } else {
            ESP_LOGW(TAG, "QMI8658 init failed");
        }
        if (pcf85063a_init(&s_rtc, bus, PCF85063A_ADDRESS) == ESP_OK) {
            s_rtc_ok = true;
            ESP_LOGI(TAG, "PCF85063A ready");
        } else {
            ESP_LOGW(TAG, "PCF85063A init failed");
        }
    }

    
    voice_ui::set_text_callback(chat_ui::ask);
    voice_ui::init();
    const int preferred=relay_preference();
    s_restore_wifi=preferred==1;
    chat_ui::route_phone(preferred!=0);
    wifi_ui::init(&s_rtc,preferred==0);
    time_tools::init(&s_rtc);
    battery::init();
    haptic::init();
    chat_ui::init();

    bsp_display_lock(0);
    settings_ui::init();
    settings_ui::on_mode([](int mode){
        char msg[40];
        snprintf(msg,sizeof(msg),R"({"type":"aw_set","mode":%d})",mode);
        return chat_ui::send_anima(msg);
    });
    relay_ui::init(set_phone_mode,ble_phone::confirm);
    watchface::init();
    eyeui::init();
    watchface::init_foreground();
    watchface::set_time(0, 0, 0);
    activity::init(s_rtc_ok ? &s_rtc : nullptr);
    assistant::init();
    assistant::set_hw_callback(script_hw_cb);
    proximity::init();
    auto dial=lv_screen_active();
    lv_obj_add_flag(dial,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(dial,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(dial,[](lv_event_t *e) {
        auto event=lv_event_get_code(e);
        if (event!=LV_EVENT_PRESSED && event!=LV_EVENT_PRESSING &&
            event!=LV_EVENT_RELEASED && event!=LV_EVENT_LONG_PRESSED) return;
        static lv_point_t start;
        static bool moved=false;
        static int excursion=0;
        static uint32_t began=0;
        auto dev=lv_indev_active();
        if (!dev || dial_covered() || chat_ui::is_busy()) return;
        lv_point_t p;
        lv_indev_get_point(dev,&p);
        if (event==LV_EVENT_PRESSED) { start=p; moved=false; excursion=0; began=lv_tick_get(); return; }
        int dx=abs(p.x-start.x), dy=p.y-start.y;
        excursion=std::max(excursion,dx);
        if (dx>18 || abs(dy)>18) moved=true;
        if (event==LV_EVENT_LONG_PRESSED && !moved && anima_ui::dismiss()) {
            lv_indev_wait_release(dev);
            return;
        }
        if (event==LV_EVENT_LONG_PRESSED && !moved) {
            lv_indev_wait_release(dev);
            settings_ui::open();
        } else if (event==LV_EVENT_RELEASED && abs(dy)>90 && abs(dy)>dx*2) {
            if (dy<0) time_tools::open();
            else settings_ui::open();
        } else if (event==LV_EVENT_RELEASED && start.x-p.x>90 && dx>abs(dy)*2) {
            messages_ui::open();
        } else if (event==LV_EVENT_RELEASED && start.x>=90 && start.x<=320 &&
                   start.y>=260 && start.y<=396 && abs(dy)<55 && dx<90) {
            if (!moved || (excursion>=24 && lv_tick_elaps(began)>=160))
                anima_ui::contact(moved);
            return;
        } else return;
        haptic::click();
    },LV_EVENT_ALL,nullptr);
    
    clock_cb(nullptr);
    lv_timer_create(clock_cb, 1000, nullptr);
    lv_timer_create([](lv_timer_t *) {
        if (!s_clock_valid || s_aod_active || dial_covered()) return;
        float sec=s_clock_sec+((lv_tick_get()-s_clock_ms)%60000)*.001f;
        watchface::set_second_fraction(sec);
    }, 33, nullptr);
    chat_ui::start_ui_timer();
    lv_timer_create(imu_cb, 33, nullptr);
    lv_timer_create(touch_cb, 33, nullptr);
    watchface::set_battery(battery::percent());
    s_display_timer = lv_timer_create(display_cb, 20, nullptr);
    messages_ui::init([]{
        s_notice_wake=true;
        lv_timer_ready(s_display_timer);
    });
    lv_timer_create([](lv_timer_t *) {
        haptic::tick();
        anima_ui::reflex_tick(!s_aod_active && !s_mouse_mode && !dial_covered());
    }, 20, nullptr);
    lv_timer_create([](lv_timer_t *) {
        if (s_mouse_mode) {
            ESP_LOGI("MOUSE", "active ble_connected=%d adv=%d", ble_mouse::connected() ? 1 : 0, ble_mouse::advertising() ? 1 : 0);
        }
    }, 3000, nullptr);
    lv_timer_create([](lv_timer_t *) {
        const int p = battery::percent();
        if (p >= 0) watchface::set_battery(p);
    }, 30000, nullptr);
    lv_timer_create([](lv_timer_t *) {
        eyeui::set_charging(battery::charging());
    }, 2000, nullptr);
    lv_timer_create([](lv_timer_t *) {
        time_tools::tick();
        messages_ui::tick();
    }, 100, nullptr);
    lv_timer_create([](lv_timer_t *) { activity::tick(); }, 1000, nullptr);
    lv_timer_create([](lv_timer_t *) { assistant::tick(); }, 50, nullptr);
    lv_timer_create([](lv_timer_t *) { proximity::tick(); }, 500, nullptr);
    gpio_config_t boot_cfg = {};
    boot_cfg.pin_bit_mask = 1ULL << 0;
    boot_cfg.mode = GPIO_MODE_INPUT;
    boot_cfg.pull_up_en = GPIO_PULLUP_ENABLE;
    boot_cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    boot_cfg.intr_type = GPIO_INTR_DISABLE;
    gpio_config(&boot_cfg);
    lv_timer_create([](lv_timer_t *) {
        static bool prev = true;
        static uint32_t last_release = 0;
        static uint32_t press_at = 0;
        static bool long_fired = false;
        const bool now_pressed = (gpio_get_level(GPIO_NUM_0) == 0);
        const uint32_t now = lv_tick_get();
        if (now_pressed && !prev) {
            press_at = now;
            long_fired = false;
            if (dial_covered()) {
                ui::back();
                long_fired=true;
                haptic::click();
            } else if (s_aod_active) {
                eyeui::set_state(eyeui::ST_ARMED);
                if (s_display_timer) lv_timer_ready(s_display_timer);
                long_fired=true;
                haptic::click();
            } else if (last_release && now-last_release<420 && !chat_ui::is_busy()) {
                if (!assistant::trigger_event("boot_double")) time_tools::open();
                long_fired=true;
                haptic::click();
            } else if (assistant::trigger_event("boot_single")) {
                long_fired=true;
                haptic::click();
            }
        }
        if (now_pressed && !long_fired && !dial_covered() && !s_aod_active &&
            now - press_at > 1200) {
            long_fired = true;
            if (!assistant::trigger_event("boot_long")) relay_ui::open();
            haptic::click();
        }
        if (!now_pressed && prev) {
            if (!long_fired) last_release = lv_tick_get();
            else last_release = 0;
        }
        prev = now_pressed;
    }, 30, nullptr);

    
    gpio_config_t pwr_cfg = {};
    pwr_cfg.pin_bit_mask = 1ULL << 10;
    pwr_cfg.mode = GPIO_MODE_INPUT;
    pwr_cfg.pull_up_en = GPIO_PULLUP_DISABLE;
    pwr_cfg.pull_down_en = GPIO_PULLDOWN_ENABLE;
    pwr_cfg.intr_type = GPIO_INTR_DISABLE;
    gpio_config(&pwr_cfg);
    lv_timer_create([](lv_timer_t *) {
        static bool prev = false;
        static uint32_t last_press = 0;
        const bool pressed = (gpio_get_level(GPIO_NUM_10) != 0);
        if (pressed && !prev) {
            const uint32_t now = lv_tick_get();
            if (last_press && now - last_press < 480) {
                assistant::trigger_event("pwr_double");
                last_press = 0;
                haptic::click();
            } else {
                last_press = now;
                if (s_aod_active) {
                    eyeui::set_state(eyeui::ST_ARMED);
                    if (s_display_timer) lv_timer_ready(s_display_timer);
                    haptic::click();
                } else {
                    assistant::trigger_event("pwr_single");
                }
            }
        }
        prev = pressed;
    }, 30, nullptr);

    static uint32_t last_frames = 0;
    static uint32_t last_refresh = 0;
    lv_timer_create([](lv_timer_t *) {
        const uint32_t f = eyeui::frames();
        const uint32_t r = s_panel_refresh;
        const uint32_t us = eyeui::tick_us();
        ESP_LOGI("CYBER", "panel=%ufps eye=%ufps refr=%.1fms flush=%.1fms tick=%.1fms",
                 (unsigned)((r - last_refresh) / 2u),
                 (unsigned)((f - last_frames) / 2u),
                 (double)s_refr_us / 2000.0,
                 (double)s_flush_us / 2000.0,
                 (double)us / 2000.0);
        s_refr_us = 0;
        s_flush_us = 0;
        last_frames = f;
        last_refresh = r;
        eyeui::reset_tick_us();
    }, 2000, nullptr);
    if (preferred) set_phone_mode(true);
    bsp_display_unlock();

    if (s_imu_ok) {
        if (xTaskCreatePinnedToCore(imu_task, "imu", 4096, nullptr, 5, nullptr, 1)!=pdPASS)
            ESP_LOGE("STEPS","Could not start IMU task");
    }

    ESP_LOGI(TAG, "UI ready");  
}
