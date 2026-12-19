#include "wifi_ui.h"

#include <cstdio>
#include <cstring>
#include <ctime>
#include <cstdlib>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_sntp.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "eye_ui.h"
#include "ui_style.h"

extern "C" bool esp_wifi_skip_supp_pmkcaching(void) { return true; }
extern "C" const lv_font_t cjk24;

namespace {

constexpr const char *TAG = "WIFIUI";
pcf85063a_dev_t *s_rtc = nullptr;
bool s_inited = false;
bool s_driver_loaded = false;
bool s_sntp_started = false;
bool s_time_synced = false;

volatile bool s_scanning = false;
volatile bool s_scan_done = false;
volatile bool s_connected = false;
volatile bool s_got_ip = false;
volatile uint32_t s_scan_version = 0;

wifi_ap_record_t s_aps[24];
uint16_t s_ap_count = 0;

char s_saved_ssid[33];
char s_saved_pass[65];
char s_ssid_cur[33];
char s_ip[16];

lv_obj_t *s_panel = nullptr;
lv_obj_t *s_status = nullptr;
lv_obj_t *s_detail = nullptr;
lv_obj_t *s_list, *s_pass_panel, *s_pass_ta;
lv_timer_t *s_timer;
uint32_t s_list_version, s_connect_at;
char s_selected[33];
bool s_wifi_enabled = true;
uint32_t s_scan_retry_at = 0;

void set_status(const char *s) { if (s_status) ui::text(s_status, s); }

void save_credentials(const char *ssid, const char *pass) {
    nvs_handle_t h;
    if (nvs_open("wifi_cfg", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_str(h, "ssid", ssid);
    nvs_set_str(h, "pass", pass);
    nvs_commit(h);
    nvs_close(h);
}

void write_rtc_from_system() {
    if (!s_rtc) return;
    const time_t now = time(nullptr);
    struct tm tm = {};
    localtime_r(&now, &tm);
    pcf85063a_datetime_t d = {};
    d.year = (uint16_t)(tm.tm_year + 1900);
    d.month = (uint8_t)(tm.tm_mon + 1);
    d.day = (uint8_t)tm.tm_mday;
    d.dotw = (uint8_t)tm.tm_wday;
    d.hour = (uint8_t)tm.tm_hour;
    d.min = (uint8_t)tm.tm_min;
    d.sec = (uint8_t)tm.tm_sec;
    if (pcf85063a_set_time_date(s_rtc, d) == ESP_OK) {
        s_time_synced = true;
        ESP_LOGI(TAG, "RTC updated %04u-%02u-%02u %02u:%02u:%02u",
                 d.year, d.month, d.day, d.hour, d.min, d.sec);
    }
}

void ntp_task(void *) {
    for (int i = 0; i < 90; ++i) {
        if (time(nullptr) > 1700000000) { write_rtc_from_system(); break; }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    vTaskDelete(nullptr);
}

void start_sntp() {
    if (s_sntp_started) return;
    s_sntp_started = true;
    setenv("TZ", "CST-8", 1);
    tzset();
    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_setservername(1, "ntp.aliyun.com");
    esp_sntp_init();
    xTaskCreate(ntp_task, "ntp", 4096, nullptr, 3, nullptr);
    ESP_LOGI(TAG, "SNTP started");
}

void connect_to(const char *ssid, const char *pass) {
    if (!ssid || !*ssid) return;
    wifi_config_t cfg = {};
    memcpy(cfg.sta.ssid,ssid,strnlen(ssid,sizeof(cfg.sta.ssid)));
    if (pass) memcpy(cfg.sta.password,pass,strnlen(pass,sizeof(cfg.sta.password)));
    cfg.sta.threshold.authmode = (pass && *pass) ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    cfg.sta.pmf_cfg.capable = true;
    cfg.sta.pmf_cfg.required = false;

    if (ssid!=s_selected) snprintf(s_selected,sizeof(s_selected),"%s",ssid);
    s_connect_at=lv_tick_get();
    if (!s_connect_at) s_connect_at=1;
    esp_wifi_disconnect();
    esp_wifi_set_config(WIFI_IF_STA, &cfg);
    esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK) { s_connect_at=lv_tick_get()-12001; return; }
    save_credentials(ssid, pass ? pass : "");
}

void scan_now() {
    if (!s_inited || s_scanning) return;
    s_scan_retry_at=0;
    s_scanning = true;
    s_scan_done = false;
    wifi_scan_config_t sc = {};
    sc.show_hidden = false;
    esp_err_t err = esp_wifi_scan_start(&sc, false);
    if (err != ESP_OK) {
        s_scanning = false;
        
        s_scan_retry_at = lv_tick_get() + 2000;

    }
}

void on_wifi_event(void *, esp_event_base_t base, int32_t id, void *data) {
    if (base == WIFI_EVENT) {
        if (id == WIFI_EVENT_SCAN_DONE) {
            uint16_t n = (uint16_t)(sizeof(s_aps) / sizeof(s_aps[0]));
            if (esp_wifi_scan_get_ap_records(&n, s_aps) == ESP_OK) {
                s_ap_count = n;
            } else {
                s_ap_count = 0;
            }
            s_scan_version=s_scan_version+1;
            s_scanning = false;
            s_scan_done = true;
        } else if (id == WIFI_EVENT_STA_CONNECTED) {
            s_connected = true;
            const auto *ev = (const wifi_event_sta_connected_t *)data;
            std::snprintf(s_ssid_cur, sizeof(s_ssid_cur), "%.32s", (const char *)ev->ssid);
            std::snprintf(s_saved_ssid, sizeof(s_saved_ssid), "%.32s", (const char *)ev->ssid);
        } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
            s_connected = false;
            s_got_ip = false;
            s_time_synced = false;
            s_ip[0] = 0;
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        s_got_ip = true;
        s_connected = true;
        const auto *ev = (const ip_event_got_ip_t *)data;
        std::snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&ev->ip_info.ip));
        start_sntp();
    }
}

using namespace ui;

void close_pass() {
    if (!s_pass_panel) return;
    lv_obj_delete(s_pass_panel);
    s_pass_panel=s_pass_ta=nullptr;
}
void submit(lv_event_t *) {
    if (!s_pass_ta) return;
    const char *pass=lv_textarea_get_text(s_pass_ta);
    if (!*pass) return;
    connect_to(s_selected,pass);
    close_pass();
}
void choose(lv_event_t *e) {
    
    
    auto name=static_cast<const char *>(lv_event_get_user_data(e));
    snprintf(s_selected,sizeof(s_selected),"%s",name);
    if (lv_obj_get_user_data(static_cast<lv_obj_t*>(lv_event_get_current_target(e)))) {
        connect_to(s_selected,"");
        return;
    }
    s_pass_panel=page(close_pass);
    header(s_pass_panel,s_selected);
    auto ta=s_pass_ta=lv_textarea_create(s_pass_panel);
    lv_textarea_set_one_line(ta,true);
    lv_textarea_set_password_mode(ta,true);
    lv_textarea_set_max_length(ta,64);
    lv_textarea_set_placeholder_text(ta,"输入密码");
    lv_obj_set_style_text_font(ta,body(),0);
    lv_obj_set_style_text_color(ta,lv_color_hex(NAVY),0);
    lv_obj_set_style_text_color(ta,lv_color_hex(MUTED),LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_border_width(ta,0,0);
    lv_obj_set_style_radius(ta,22,0);
    fill(ta,PAPER);
    lv_obj_set_style_pad_all(ta,14,0);
    rect(ta,21,100,257,60);
    button(s_pass_panel,288,100,101,60,"连接",submit);
    auto kb=lv_keyboard_create(s_pass_panel);
    lv_keyboard_set_textarea(kb,ta);
    lv_obj_set_align(kb,LV_ALIGN_TOP_LEFT);
    rect(kb,10,182,390,263);
    lv_obj_set_style_bg_opa(kb,LV_OPA_TRANSP,0);
    lv_obj_set_style_pad_all(kb,2,0);
    lv_obj_set_style_pad_row(kb,7,0);
    lv_obj_set_style_pad_column(kb,3,0);
    lv_obj_set_style_border_width(kb,0,0);
    lv_obj_set_style_border_width(kb,0,LV_PART_ITEMS);
    lv_obj_set_style_radius(kb,12,LV_PART_ITEMS);
    lv_obj_set_style_text_font(kb,&lv_font_montserrat_18,LV_PART_ITEMS);
    lv_obj_set_style_text_color(kb,lv_color_hex(NAVY),LV_PART_ITEMS);
    lv_obj_set_style_bg_color(kb,lv_color_hex(PAPER),LV_PART_ITEMS);
    lv_obj_set_style_bg_color(kb,lv_color_hex(LINE),uint32_t(LV_PART_ITEMS)|LV_STATE_PRESSED);
    lv_obj_add_event_cb(kb,submit,LV_EVENT_READY,nullptr);
    lv_obj_add_event_cb(kb,go_back,LV_EVENT_CANCEL,nullptr);
}
void networks() {
    int scroll=lv_obj_get_scroll_y(s_list);
    lv_obj_clean(s_list);
    for (int i=0;i<s_ap_count;i++) {
        const auto &ap=s_aps[i];
        if (!ap.ssid[0]) continue;
        auto row=lv_button_create(s_list);
        base(row);
        lv_obj_set_size(row,344,78);
        lv_obj_set_style_radius(row,22,0);
        tint(row,PAPER);
        bool open=ap.authmode==WIFI_AUTH_OPEN;
        line(row,(const char*)ap.ssid,19,23,223,body(),NAVY,LV_TEXT_ALIGN_LEFT);
        if (open) label(row,"开放",small(),MUTED,238,26);
        int bars=ap.rssi>-60 ? 3 : ap.rssi>-75 ? 2 : 1;
        for (int j=0;j<3;j++) box(row,284+j*7,42-6*j,5,8+6*j,j<bars ? NAVY : LINE,2);
        label(row,LV_SYMBOL_RIGHT,&lv_font_montserrat_14,MUTED,316,31);
        char *name=strdup((const char*)ap.ssid);
        if (!name) { lv_obj_delete(row); continue; }
        lv_obj_set_user_data(row,(void*)(intptr_t)open);
        lv_obj_add_event_cb(row,choose,LV_EVENT_CLICKED,name);
        lv_obj_add_event_cb(row,[](lv_event_t *e){free(lv_event_get_user_data(e));},LV_EVENT_DELETE,name);
    }
    if (scroll>0) { lv_obj_update_layout(s_list); lv_obj_scroll_to_y(s_list,scroll,LV_ANIM_OFF); }
}
void update(lv_timer_t *) {
    if (!front(s_panel)) return;
    if (s_scan_retry_at && (int32_t)(lv_tick_get()-s_scan_retry_at)>=0) {
        s_scan_retry_at=0;
        scan_now();
    }
    if (!s_scanning && s_list_version!=s_scan_version) {
        s_list_version=s_scan_version;
        networks();
    }
    bool waiting=s_connect_at && lv_tick_elaps(s_connect_at)<12000;
    if (s_connected && s_got_ip && (!waiting || !strcmp(s_ssid_cur,s_selected))) {
        s_connect_at=0;
        set_status(s_ssid_cur);
        char buf[64];
        snprintf(buf,sizeof(buf),"%s   %s",s_scanning ? "正在搜索" : "已连接",s_ip);
        text(s_detail,buf);
    } else {
        set_status(waiting ? "正在连接" : s_scanning ? "正在搜索" :
                   s_connect_at ? "连接失败" : s_ap_count ? "附近的网络" : "没有找到网络");
        text(s_detail,waiting ? s_selected : s_scanning ? "正在查找附近的网络" :
             s_connect_at ? "请重新选择网络并检查密码" : s_ap_count ? "点按网络进行连接" : "轻点右上角重新搜索");
    }
}
} 
namespace wifi_ui {

void init(pcf85063a_dev_t *rtc,bool start) {
    s_rtc = rtc;
    if (s_inited) return;

    esp_err_t nvs = nvs_flash_init();
    if (nvs == ESP_ERR_NVS_NO_FREE_PAGES || nvs == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs = nvs_flash_init();
    }
    if (nvs != ESP_OK) { ESP_LOGE(TAG, "nvs init failed"); return; }

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                                        &on_wifi_event, nullptr, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                                        &on_wifi_event, nullptr, nullptr));
    s_inited=true;
    s_wifi_enabled=start;
    if (!start) return;
    if (!restore_driver() || esp_wifi_start()!=ESP_OK) {
        s_wifi_enabled=false;
        ESP_LOGE(TAG,"Wi-Fi initialization failed");
        return;
    }
    ESP_LOGI(TAG, "WiFi station started");

    nvs_handle_t h;
    size_t sl = sizeof(s_saved_ssid), pl = sizeof(s_saved_pass);
    if (nvs_open("wifi_cfg", NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_str(h, "ssid", s_saved_ssid, &sl) == ESP_OK &&
            nvs_get_str(h, "pass", s_saved_pass, &pl) == ESP_OK) {
            nvs_close(h);
            ESP_LOGI(TAG, "auto connect saved ssid=%s", s_saved_ssid);
            connect_to(s_saved_ssid, s_saved_pass);
            return;
        }
        nvs_close(h);
    }
}

void open() {
    if (s_panel || !s_inited) return;
    set_enabled(true);
    s_panel=page(close);
    header(s_panel,"Wi-Fi");
    button(s_panel,315,22,56,56,LV_SYMBOL_REFRESH,[](lv_event_t *) {
        scan_now();
        update(nullptr);
    },SAND,NAVY,&lv_font_montserrat_20);
    auto card=box(s_panel,33,93,344,88,NAVY,27);
    label(card,LV_SYMBOL_WIFI,&lv_font_montserrat_22,CREAM,20,30);
    s_status=line(card,"",68,11,253,body(),CREAM,LV_TEXT_ALIGN_LEFT);
    s_detail=line(card,"",68,48,260,small(),LINE,LV_TEXT_ALIGN_LEFT);
    s_list=box(s_panel,24,192,362,250,CREAM);
    column(s_list,8);
    s_timer=lv_timer_create(update,200,nullptr);
    s_list_version=s_scan_version;
    networks();
    scan_now();
    update(nullptr);
}
void close() {
    if (!s_panel) return;
    close_pass();
    lv_timer_delete(s_timer);
    lv_obj_delete(s_panel);
    s_panel=s_list=s_status=s_detail=nullptr;
    s_scan_retry_at=0;
}
bool is_open() { return s_panel != nullptr; }
bool is_enabled() { return s_wifi_enabled; }
bool connected() { return s_connected && s_got_ip; }
bool proximity_scan() {
    if (!s_inited || !s_wifi_enabled || s_scanning || s_panel) return false;
    scan_now();
    return true;
}
bool proximity_done() {
    if (!s_scan_done) return false;
    s_scan_done = false;
    return true;
}
int proximity_count() { return (int)s_ap_count; }
void proximity_ap(int i, char *ssid, int n, int *rssi) {
    if (!ssid || n <= 0) return;
    ssid[0] = 0;
    if (i < 0 || i >= (int)s_ap_count) return;
    std::snprintf(ssid, n, "%s", (const char *)s_aps[i].ssid);
    if (rssi) *rssi = s_aps[i].rssi;
}


void release_driver() {
    if (s_driver_loaded && esp_wifi_deinit()==ESP_OK) s_driver_loaded=false;
}
bool restore_driver() {
    if (s_driver_loaded) return true;
    wifi_init_config_t cfg=WIFI_INIT_CONFIG_DEFAULT();
    if (esp_wifi_init(&cfg)!=ESP_OK) return false;
    if (esp_wifi_set_mode(WIFI_MODE_STA)!=ESP_OK) {
        esp_wifi_deinit();
        return false;
    }
    s_driver_loaded=true;
    return true;
}
void set_enabled(bool on) {
    if (on == s_wifi_enabled) return;
    if (on) {
        if (!restore_driver() || esp_wifi_start()!=ESP_OK) return;
        s_wifi_enabled=true;
        esp_wifi_connect();
    } else {
        s_wifi_enabled=false;
        esp_wifi_stop();
        s_scan_done=true; s_ap_count=0;
        s_connected=false; s_got_ip=false; s_scanning=false; s_connect_at=0;
    }
}

}  
