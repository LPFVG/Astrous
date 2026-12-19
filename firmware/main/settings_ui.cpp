#include "settings_ui.h"
#include <algorithm>
#include <cstdio>
#include "relay_ui.h"
#include "messages_ui.h"
#include "esp_err.h"
#include "bsp/display.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "ui_style.h"
#include "wifi_ui.h"

namespace {
using namespace ui;
lv_obj_t *layer, *network, *toggle, *value, *slider, *relay_status, *unread;
lv_timer_t *poll;
int level=100, saved=100;
bool loaded=false;

void save() {
    if (level==saved) return;
    nvs_handle_t h;
    if (nvs_open("ui",NVS_READWRITE,&h)!=ESP_OK) return;
    if (nvs_set_i32(h,"bright",level)==ESP_OK && nvs_commit(h)==ESP_OK) saved=level;
    nvs_close(h);
}
void apply(int pct) {
    level=std::clamp(pct,20,100);
    bsp_display_brightness_set(level);
    if (!layer) return;
    char buf[12];
    snprintf(buf,sizeof(buf),"%d%%",level);
    text(value,buf);
    if (lv_slider_get_value(slider)!=level) lv_slider_set_value(slider,level,LV_ANIM_OFF);
}
void refresh(lv_timer_t *) {
    if (!front(layer)) return;
    const bool on=wifi_ui::is_enabled() && !relay_ui::enabled();
    const bool relay=relay_ui::enabled();
    text(relay_status,relay_ui::status());
    lv_obj_set_state(toggle,LV_STATE_DISABLED,relay);
    lv_obj_set_flag(unread,LV_OBJ_FLAG_HIDDEN,!messages_ui::unread());
    if (on!=lv_obj_has_state(toggle,LV_STATE_CHECKED)) {
        if (on) lv_obj_add_state(toggle,LV_STATE_CHECKED);
        else lv_obj_remove_state(toggle,LV_STATE_CHECKED);
    }
    text(network,relay ? "中继期间暂停" : !on ? "已关闭" : wifi_ui::connected() ? "已连接" : "选择网络");
}
void wireless(lv_event_t *) {
    if (relay_ui::enabled()) { relay_ui::open(); return; }
    if (!wifi_ui::is_enabled()) wifi_ui::set_enabled(true);
    refresh(nullptr);
    wifi_ui::open();
}
void power(lv_event_t *) {
    if (relay_ui::enabled()) return;
    wifi_ui::set_enabled(lv_obj_has_state(toggle,LV_STATE_CHECKED));
    refresh(nullptr);
}
void relay(lv_event_t *) { relay_ui::open(); }
void adjust(lv_event_t *e) {
    if (lv_event_get_code(e)==LV_EVENT_VALUE_CHANGED) apply(lv_slider_get_value(slider));
    if (lv_event_get_code(e)==LV_EVENT_RELEASED || lv_event_get_code(e)==LV_EVENT_PRESS_LOST) save();
}
} 
namespace settings_ui {
void init() {
    if (loaded) return;
    loaded=true;
    nvs_handle_t h;
    int32_t pct=100;
    if (nvs_open("ui",NVS_READONLY,&h)==ESP_OK) {
        if (nvs_get_i32(h,"bright",&pct)!=ESP_OK) pct=100;
        nvs_close(h);
    }
    apply(pct);
    saved=level;
}
int brightness() { init(); return level; }
void set_brightness(int pct) { init(); apply(pct); save(); }
bool is_open() { return layer; }
lv_obj_t *root() { return layer; }
void close() {
    if (!layer) return;
    save();
    lv_timer_delete(poll);
    lv_obj_delete(layer);
    layer=nullptr;
}
void open() {
    if (layer) return;
    init();
    layer=page(close);
    header(layer,"设置");
    button(layer,315,22,56,56,LV_SYMBOL_ENVELOPE,[](lv_event_t*) {messages_ui::open();},SAND,NAVY,&lv_font_montserrat_20);
    unread=box(layer,355,25,12,12,RED,6);
    auto panel=box(layer,24,94,362,182,PAPER,32);
    auto wifi=button(panel,0,0,254,90,"",wireless,PAPER);
    label(wifi,LV_SYMBOL_WIFI,&lv_font_montserrat_22,NAVY,20,32);
    label(wifi,"Wi-Fi",&lv_font_montserrat_22,NAVY,68,15);
    network=label(wifi,"",small(),MUTED,68,47);
    label(wifi,LV_SYMBOL_RIGHT,&lv_font_montserrat_16,MUTED,219,35);
    toggle=lv_switch_create(panel);
    rect(toggle,267,24,74,42);
    lv_obj_set_style_bg_color(toggle,lv_color_hex(LINE),0);
    lv_obj_set_style_bg_color(toggle,lv_color_hex(NAVY),uint32_t(LV_PART_INDICATOR)|LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(toggle,lv_color_hex(PAPER),LV_PART_KNOB);
    lv_obj_set_style_pad_all(toggle,-4,LV_PART_KNOB);
    lv_obj_set_style_anim_duration(toggle,160,0);
    lv_obj_set_ext_click_area(toggle,10);
    lv_obj_add_event_cb(toggle,power,LV_EVENT_VALUE_CHANGED,nullptr);
    box(panel,22,90,318,1,LINE);
    auto phone=button(panel,0,92,362,90,"",relay,PAPER);
    label(phone,LV_SYMBOL_BLUETOOTH,&lv_font_montserrat_28,NAVY,26,28);
    label(phone,"手机中继",body(),NAVY,68,11);
    relay_status=label(phone,"",small(),MUTED,68,48);
    label(phone,LV_SYMBOL_RIGHT,&lv_font_montserrat_16,MUTED,321,36);

    auto light=box(layer,24,290,362,118,PAPER,32);
    label(light,"屏幕亮度",body(),NAVY,23,15);
    value=line(light,"",229,19,109,&lv_font_montserrat_22,NAVY,LV_TEXT_ALIGN_RIGHT);
    slider=lv_slider_create(light);
    rect(slider,34,73,294,12);
    lv_slider_set_range(slider,20,100);
    lv_obj_set_ext_click_area(slider,23);
    lv_obj_set_style_bg_color(slider,lv_color_hex(SAND),0);
    lv_obj_set_style_bg_color(slider,lv_color_hex(NAVY),LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(slider,lv_color_hex(PAPER),LV_PART_KNOB);
    lv_obj_set_style_border_width(slider,4,LV_PART_KNOB);
    lv_obj_set_style_border_color(slider,lv_color_hex(NAVY),LV_PART_KNOB);
    lv_obj_set_style_pad_all(slider,12,LV_PART_KNOB);
    lv_obj_add_event_cb(slider,adjust,LV_EVENT_ALL,nullptr);
    apply(level);
    line(layer,"表盘上滑打开工具，左滑查看消息",37,436,336,small(),MUTED);
    refresh(nullptr);
    poll=lv_timer_create(refresh,350,nullptr);
}
} 
