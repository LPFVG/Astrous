#include "relay_ui.h"
#include "ui_style.h"
#include <cstdio>
#include <string>

namespace {
using namespace ui;
void (*toggle)(bool);
void (*respond)(int,bool);
lv_obj_t *root,*state_label,*detail,*power,*core,*pair_page;
bool active=false,ready=false;
std::string state="已关闭",hint="开启后，手表通过手机连接服务器。语音仍在手表上唤醒。";
int pin=-1;

void draw() {
    if (!root) return;
    text(state_label,state.c_str());
    text(detail,hint.c_str());
    text(lv_obj_get_child(power,0),active ? "关闭中继" : "开启中继");
    tint(power,active ? SAND : NAVY);
    ink(lv_obj_get_child(power,0),active ? NAVY : CREAM);
    fill(core,ready ? GREEN : active ? NAVY : MUTED);
    motion(state_label,5,0);
}
void answer(bool accept) {
    int code=pin;
    relay_ui::pairing(-1);
    if (respond) respond(code,accept);
}
}
namespace relay_ui {
void init(void (*callback)(bool),void (*answer_cb)(int,bool)) {
    toggle=callback;
    respond=answer_cb;
}
bool enabled() { return active; }
const char *status() { return state.c_str(); }
void update(bool on,const char *name,const char *description,bool online) {
    if (active==on && ready==online && state==name && hint==description) return;
    active=on;
    ready=online;
    state=name;
    hint=description;
    draw();
}
void close() {
    if (!root) return;
    lv_obj_delete(root);
    root=nullptr;
}
void open() {
    if (root) return;
    root=page(close);
    header(root,"手机中继");
    for (int d:{130,108}) {
        auto ring=box(root,205-d/2,155-d/2,d,d,CREAM,d/2);
        lv_obj_set_style_border_width(ring,1,0);
        lv_obj_set_style_border_color(ring,lv_color_hex(LINE),0);
    }
    core=box(root,162,112,86,86,NAVY,43);
    lv_obj_center(label(core,LV_SYMBOL_BLUETOOTH,&lv_font_montserrat_40,CREAM,0,0));
    state_label=line(root,"",30,233,350,title());
    detail=label(root,"",small(),MUTED,45,286);
    lv_obj_set_width(detail,320);
    lv_obj_set_style_text_align(detail,LV_TEXT_ALIGN_CENTER,0);
    lv_obj_set_style_text_line_space(detail,4,0);
    power=button(root,47,391,316,66,"",[](lv_event_t *) { if (toggle) toggle(!active); });
    draw();
}
void pairing(int code) {
    if (code==pin) return;
    if (pair_page) { lv_obj_delete(pair_page); pair_page=nullptr; }
    pin=code;
    if (pin<0) return;
    pair_page=page([]{answer(false);});
    auto symbol=box(pair_page,168,48,74,74,NAVY,37);
    lv_obj_center(label(symbol,LV_SYMBOL_BLUETOOTH,&lv_font_montserrat_34,CREAM,0,0));
    line(pair_page,"确认配对",45,145,320,title());
    char value[10]; snprintf(value,sizeof(value),"%06u",unsigned(pin)%1000000);
    auto number=line(pair_page,value,38,209,334,&lv_font_montserrat_44);
    lv_obj_set_style_text_letter_space(number,5,0);
    line(pair_page,"请核对手机上的六位数字",27,296,356,body(),MUTED);
    button(pair_page,38,376,156,68,"拒绝",[](lv_event_t *){answer(false);},SAND,NAVY);
    button(pair_page,206,376,166,68,"一致",[](lv_event_t *){answer(true);});
}
}
