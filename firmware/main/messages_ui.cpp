#include "messages_ui.h"
#include "haptic.h"
#include "ui_style.h"
#include <deque>
#include <string>
#include <cstdio>

namespace {
using namespace ui;
struct Message {
    int id;
    std::string source, sender, body, time;
    int ongoingId;
    bool read=false;
};
std::deque<Message> messages;
int serial=0;
lv_obj_t *inbox,*list,*popup,*detail,*confirm,*progress;
struct LiveText {
    int id=0;
    lv_obj_t *sender=nullptr,*body=nullptr;
    void update(const Message &m) {
        if (id!=m.id) return;
        text(sender,m.sender.c_str());
        text(body,m.body.c_str());
    }
};
LiveText preview,expanded;
uint32_t displayed=0;
bool dirty=false;
void (*wake_screen)();
constexpr uint32_t Duration=6000;

void badge(lv_obj_t *p,const Message &m,int x,int y) {
    bool qq=m.source=="QQ", chat=m.source=="微信";
    auto icon=box(p,x,y,52,52,qq ? 0x365F88 : chat ? GREEN : NAVY,26);
    lv_obj_center(label(icon,qq ? "QQ" : chat ? LV_SYMBOL_ENVELOPE : LV_SYMBOL_BELL,
                  qq ? &lv_font_montserrat_16 : &lv_font_montserrat_20,PAPER,0,0));
}
void summary(lv_obj_t *p,const Message &m,int y) {
    badge(p,m,44,y);
    line(p,m.source.c_str(),112,y+10,178,body(),NAVY,LV_TEXT_ALIGN_LEFT);
    line(p,m.time.c_str(),256,y+15,106,&lv_font_montserrat_18,MUTED,LV_TEXT_ALIGN_RIGHT);
}
void dismiss() {
    if (popup) lv_obj_delete(popup);
    popup=progress=nullptr;
    preview={};
}
void close_detail() {
    lv_obj_delete(detail);
    detail=nullptr;
    expanded={};
}
void view(lv_event_t *e) {
    auto id=(intptr_t)lv_event_get_user_data(e);
    for (auto &m:messages) {
        if (m.id!=id) continue;
        m.read=true;
        dirty=true;
        if (detail) close_detail();
        detail=page(close_detail);
        header(detail,"消息详情");
        summary(detail,m,96);
        auto card=box(detail,31,169,348,286,PAPER,30);
        column(card,14,21);
        auto title=label(card,m.sender.c_str(),body(),NAVY,0,0);
        lv_obj_set_width(title,306);
        box(card,0,0,306,1,LINE);
        auto bodyText=label(card,m.body.c_str(),body(),NAVY,0,0);
        lv_obj_set_width(bodyText,306);
        lv_obj_set_style_text_line_space(bodyText,6,0);
        expanded={m.id,title,bodyText};
        
        dismiss();
        return;
    }
}
void popup_now() {
    const auto &m=messages.front();
    dismiss();
    
    popup=page(dismiss,false);
    summary(popup,m,53);
    auto card=box(popup,28,127,354,227,PAPER,34);
    auto sender=line(card,m.sender.c_str(),23,19,308,title(),NAVY,LV_TEXT_ALIGN_LEFT);
    auto body=line(card,m.body.c_str(),23,72,308,ui::body(),NAVY,LV_TEXT_ALIGN_LEFT);
    lv_obj_set_height(body,139);
    lv_obj_set_style_text_line_space(body,3,0);
    preview={m.id,sender,body};
    button(popup,37,378,144,64,"稍后",go_back,SAND,NAVY);
    button(popup,193,378,180,64,"查看",view,NAVY,CREAM,ui::body(),m.id);
    box(popup,145,464,120,4,LINE,2);
    progress=box(popup,145,464,120,4,NAVY,2);
    motion(card,9,0);
    displayed=lv_tick_get();
}
void close_inbox() {
    lv_obj_delete(inbox);
    inbox=list=nullptr;
}
void build() {
    dirty=false;
    int scroll=list ? lv_obj_get_scroll_y(list) : 0;
    if (list) lv_obj_delete(list);
    list=box(inbox,20,95,370,364,CREAM);
    if (messages.empty()) {
        emblem(list,LV_SYMBOL_ENVELOPE);
        line(list,"还没有消息",15,249,340);
        line(list,"请在手机端开启通知同步",15,297,340,small(),MUTED);
        return;
    }
    column(list,10);
    for (auto &m:messages) {
        auto row=button(list,0,0,350,114,"",view,PAPER,NAVY,body(),m.id);
        lv_obj_set_style_radius(row,28,0);
        badge(row,m,16,30);
        line(row,m.source.c_str(),82,10,175,small(),MUTED,LV_TEXT_ALIGN_LEFT);
        line(row,m.time.c_str(),262,13,67,&lv_font_montserrat_16,MUTED,LV_TEXT_ALIGN_RIGHT);
        line(row,m.sender.c_str(),82,38,246,body(),NAVY,LV_TEXT_ALIGN_LEFT);
        line(row,m.body.c_str(),82,76,246,small(),MUTED,LV_TEXT_ALIGN_LEFT);
        if (!m.read) box(row,55,26,13,13,RED,7);
    }
    lv_obj_update_layout(list);
    if (scroll>0) lv_obj_scroll_to_y(list,scroll,LV_ANIM_OFF);
}
void cancel() { lv_obj_delete(confirm); confirm=nullptr; }
void ask_clear(lv_event_t *) {
    if (messages.empty()) return;
    confirm=page(cancel);
    emblem(confirm,LV_SYMBOL_TRASH);
    line(confirm,"清空消息？",25,247,360,title());
    line(confirm,"仅清空手表上的消息",20,302,370,body(),MUTED);
    button(confirm,38,377,156,66,"取消",go_back,SAND,NAVY);
    button(confirm,206,377,166,66,"清空",[](lv_event_t *) {
        messages.clear();
        cancel();
        build();
    },RED);
}
}
namespace messages_ui {
void init(void (*wake)()) { wake_screen=wake; }
int unread() {
    int n=0;
    for (auto &m:messages) if (!m.read) n++;
    return n;
}
void open() {
    if (inbox) return;
    inbox=page(close_inbox);
    header(inbox,"通知记录");
    button(inbox,315,22,56,56,LV_SYMBOL_TRASH,ask_clear,SAND,NAVY,&lv_font_montserrat_18);
    build();
}
void post(const char *app,const char *sender,const char *body,const char *time,int ongoingId,bool refresh) {
    if (!app || !*app || !sender || !body || !*body || !time) return;
    if (strlen(app)>180 || strlen(sender)>180 || strlen(body)>1400 || strlen(time)>10) return;
    
    if (ongoingId>0) {
        for (auto &m:messages) {
            if (m.ongoingId!=ongoingId || m.source!=app) continue;
            m.sender=sender;
            m.body=body;
            preview.update(m);
            expanded.update(m);
            dirty=true;
            return;
        }
        if (refresh) return; 
    }
    messages.push_front({++serial,app,sender,body,time,ongoingId});
    if (messages.size()>12) messages.pop_back();
    dirty=true;
    haptic::notice();
    if (wake_screen) wake_screen();
    popup_now();
}
void tick() {
    if (inbox && dirty && front(inbox) && !lv_obj_is_scrolling(list)) build();
    if (popup) {
        uint32_t elapsed=lv_tick_elaps(displayed);
        if (elapsed>=Duration) dismiss();
        else if (front(popup)) lv_obj_set_width(progress,120-elapsed/50);
    }
}
}
