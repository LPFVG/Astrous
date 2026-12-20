#include "settings_ui.h"
#include <algorithm>
#include <atomic>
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
std::atomic<bool> hearing{false};

lv_obj_t *modePage=nullptr,*modeButton=nullptr,*rows[3]{},*modeHint=nullptr;
bool (*sendMode)(int)=nullptr;
int selection=-1;
uint32_t until=0;
const char *names[]={"日常","勿扰","空闲"};
void refreshMode(){
    int mode=settings_ui::mode();
    if(layer)text(lv_obj_get_child(modeButton,0),mode<0?"陪伴":names[mode]);
    if(!modePage)return;
    for(int i=0;i<3;++i){
        const bool chosen=mode==i;
        tint(rows[i],chosen?NAVY:PAPER);
        ink(lv_obj_get_child(rows[i],0),chosen?CREAM:NAVY);
        ink(lv_obj_get_child(rows[i],1),chosen?SAND:MUTED);
        lv_obj_set_flag(lv_obj_get_child(rows[i],2),LV_OBJ_FLAG_HIDDEN,!chosen);
        lv_obj_set_state(rows[i],LV_STATE_DISABLED,mode<0);
    }
    char hint[64];
    if(mode==2)snprintf(hint,sizeof(hint),"剩余 %lu 分钟",(unsigned long)((until-lv_tick_get()+59999)/60000));
    else snprintf(hint,sizeof(hint),"%s",mode<0?"连接服务后可设置":"与手机同步");
    text(modeHint,hint);
}
void closeMode(){
    lv_obj_delete(modePage);modePage=nullptr;
    refreshMode();
}
void openMode(lv_event_t*){
    if(modePage)return;
    modePage=page(closeMode);
    header(modePage,"陪伴状态");
    const char *details[]={"只回应声音和触摸","暂停感知和主动提醒","允许主动提醒 30 分钟"};
    for(int j=0;j<3;++j){
        int i=(j+1)%3;
        auto row=rows[i]=box(modePage,26,101+j*108,358,96,PAPER,28);
        lv_obj_add_flag(row,LV_OBJ_FLAG_CLICKABLE);
        label(row,names[i],body(),NAVY,25,13);
        label(row,details[i],small(),MUTED,25,51);
        label(row,LV_SYMBOL_OK,&lv_font_montserrat_22,CREAM,300,37);
        lv_obj_add_event_cb(row,[](lv_event_t *ev){
            int next=(intptr_t)lv_event_get_user_data(ev);
            if(next==settings_ui::mode())return;
            if(sendMode&&sendMode(next))text(modeHint,"正在同步");
            else text(modeHint,"连接服务后可设置");
        },LV_EVENT_CLICKED,(void*)(intptr_t)i);
    }
    modeHint=line(modePage,"",30,438,350,small(),MUTED);
    refreshMode();
}

void toggle_hearing(lv_event_t *ev) {
    auto sw=lv_event_get_target_obj(ev);
    const bool enable=lv_obj_has_state(sw,LV_STATE_CHECKED);
    nvs_handle_t h;
    if (nvs_open("ui",NVS_READWRITE,&h)==ESP_OK) {
        if (nvs_set_i32(h,"hear",enable)==ESP_OK && nvs_commit(h)==ESP_OK) hearing.store(enable);
        nvs_close(h);
    }
    lv_obj_set_state(sw,LV_STATE_CHECKED,hearing.load());
}
void style_switch(lv_obj_t *sw) {
    lv_obj_set_style_bg_color(sw,lv_color_hex(LINE),0);
    lv_obj_set_style_bg_color(sw,lv_color_hex(NAVY),uint32_t(LV_PART_INDICATOR)|LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(sw,lv_color_hex(PAPER),LV_PART_KNOB);
    lv_obj_set_style_pad_all(sw,-4,LV_PART_KNOB);
    lv_obj_set_style_anim_duration(sw,160,0);
    lv_obj_set_ext_click_area(sw,10);
}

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
    if(modePage||front(layer))refreshMode();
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
void on_mode(bool (*send)(int)){sendMode=send;}
int mode(){
    if(selection==2 && int32_t(until-lv_tick_get())<=0)selection=0;
    return selection;
}
void sync_mode(int state,int seconds){
    if(state < -1 || state>2 || seconds<0 || seconds>1800)return;
    selection=state;
    until=lv_tick_get()+uint32_t(seconds)*1000;
    refreshMode();
}
void init() {
    if (loaded) return;
    loaded=true;
    nvs_handle_t h;
    int32_t pct=100;
    if (nvs_open("ui",NVS_READONLY,&h)==ESP_OK) {
        if (nvs_get_i32(h,"bright",&pct)!=ESP_OK) pct=100;
        int32_t value=0;
        hearing.store(nvs_get_i32(h,"hear",&value)==ESP_OK && value==1);
        nvs_close(h);
    }
    apply(pct);
    saved=level;
}
bool sound_reaction() { return hearing.load(); }
int brightness() { init(); return level; }
void set_brightness(int pct) { init(); apply(pct); save(); }
bool is_open() { return layer; }
lv_obj_t *root() { return layer; }
void close() {
    if (!layer) return;
    if(modePage)closeMode();
    save();
    lv_timer_delete(poll);
    lv_obj_delete(layer);
    layer=nullptr;
}
void open() {
    if (layer) return;
    init();
    layer=page(close);
    button(layer,39,22,56,56,LV_SYMBOL_LEFT,go_back,SAND,NAVY,&lv_font_montserrat_20);
    label(layer,"设置",title(),NAVY,110,30);
    modeButton=button(layer,193,22,110,56,"陪伴",openMode,NAVY,CREAM,body());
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
    style_switch(toggle);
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
    auto sound=box(layer,39,418,332,58,PAPER,29);
    label(sound,"音量感知",body(),NAVY,22,12);
    auto sw=lv_switch_create(sound);
    rect(sw,232,9,70,40);
    style_switch(sw);
    lv_obj_set_state(sw,LV_STATE_CHECKED,hearing.load());
    lv_obj_add_event_cb(sw,toggle_hearing,LV_EVENT_VALUE_CHANGED,nullptr);
    refresh(nullptr);
    poll=lv_timer_create(refresh,350,nullptr);
}
} 
