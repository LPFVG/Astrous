#include "time_tools.h"
#include <algorithm>
#include <cstdio>
#include "assistant.h"
#include "esp_timer.h"
#include "haptic.h"
#include "ui_style.h"

extern "C" const lv_font_t aod_num96, time_num60;

namespace {
using namespace ui;
enum Mode { Alarm, Stopwatch, Focus, Counter, Scripts, Modes };
const char *const tabs[] = {"闹钟","秒表","专注","计数","脚本"};
constexpr int64_t Second = 1000000LL;
struct Timer {
    int64_t elapsed = 0, started = 0;
    bool running = false;
    int64_t value(int64_t now) const { return elapsed + (running ? now-started : 0); }
    void toggle(int64_t now) {
        elapsed = value(now);
        started = now;
        running = !running;
    }
} stopwatch, focus;
bool working = true;
int64_t period() { return (working ? 25 : 5) * 60 * Second; }
int hour=7, minute=0, count=0;
bool enabled=false;
pcf85063a_dev_t *rtc=nullptr;

lv_obj_t *root, *heading, *content, *marker, *selection, *alert, *confirmation;
Mode mode=Alarm;
struct Controls {
    lv_obj_t *number, *fraction, *caption, *action, *arc, *list;
    lv_obj_t *script[12], *status[12];
    int last_second = -1;
    uint32_t checked_at = 0;
} view;
int pending_slot=-1, pending_id=0;

void refresh(int64_t now, bool force=false);
void build();
void dismiss() {
    haptic::stop();
    lv_obj_delete(alert);
    alert=nullptr;
}
void ring(bool alarm) {
    haptic::alarm(5000);
    if (alert) lv_obj_delete(alert);
    alert=page(dismiss);
    emblem(alert,alarm ? LV_SYMBOL_BELL : LV_SYMBOL_LOOP,RED);
    line(alert,alarm ? "闹钟响了" : working ? "休息结束" : "专注完成",30,248,350,title());
    char info[64];
    if (alarm) snprintf(info,sizeof(info),"%02d:%02d",hour,minute);
    else snprintf(info,sizeof(info),"%s",working ? "可以开始下一轮了" : "起身走走，休息 5 分钟");
    line(alert,info,20,302,370,alarm ? &lv_font_montserrat_28 : body(),MUTED);
    button(alert,55,385,300,68,alarm ? "停止响铃" : "知道了",go_back);
}
void cancel_confirm() {
    lv_obj_delete(confirmation);
    confirmation=nullptr;
}
void confirm(lv_event_t *) {
    cancel_confirm();
    if (mode==Scripts) {
        if (assistant::script_id(pending_slot)==pending_id) assistant::remove_by_slot(pending_slot);
        build();
    } else {
        if (mode==Counter) count=0;
        if (mode==Stopwatch) stopwatch={};
        if (mode==Focus) { focus={}; working=true; }
        refresh(esp_timer_get_time(),true);
    }
}
void ask(lv_event_t *e) {
    const bool script=mode==Scripts;
    if ((mode==Counter && !count) || (mode==Stopwatch && !stopwatch.running && !stopwatch.elapsed) ||
        (mode==Focus && working && !focus.elapsed && !focus.running)) return;
    if (script) {
        pending_slot=(intptr_t)lv_event_get_user_data(e);
        pending_id=assistant::script_id(pending_slot);
    }
    confirmation=page(cancel_confirm);
    emblem(confirmation,script ? LV_SYMBOL_TRASH : LV_SYMBOL_REFRESH);
    line(confirmation,script ? "删除脚本？" : mode==Counter ? "清空计数？" : "重置计时？",20,246,370,title());
    line(confirmation,script ? assistant::script_name(pending_slot) : "当前记录将被清除",40,301,330,body(),MUTED);
    button(confirmation,43,380,156,66,"取消",go_back,SAND,NAVY);
    button(confirmation,211,380,156,66,script ? "删除" : "重置",confirm,RED);
}
void run(lv_event_t *e) {
    int slot=(intptr_t)lv_event_get_user_data(e);
    bool ok=assistant::script_running(slot) ? assistant::stop_script(slot) : assistant::run_script(slot);
    if (!ok) { text(view.status[slot],"无法运行"); return; }
    refresh(esp_timer_get_time(),true);
}
void scripts() {
    view.list=box(content,21,7,368,291,CREAM);
    column(view.list,9);
    for (int i=0;i<12;i++) {
        const char *name=assistant::script_name(i);
        if (!name || !*name) continue;
        auto row=box(view.list,0,0,354,91,PAPER,25);
        line(row,name,16,12,180,body(),NAVY,LV_TEXT_ALIGN_LEFT);
        view.status[i]=line(row,"",17,51,174,small(),MUTED,LV_TEXT_ALIGN_LEFT);
        view.script[i]=button(row,201,19,86,54,"运行",run,NAVY,CREAM,small(),i);
        button(row,293,19,54,54,LV_SYMBOL_TRASH,ask,PAPER,RED,&lv_font_montserrat_18,i);
    }
    if (!assistant::script_count()) {
        emblem(content,LV_SYMBOL_LIST);
        line(content,"还没有脚本",20,230,370);
        line(content,"试着让助手创建一个提醒",20,272,370,small(),MUTED);
    }
}
void adjust(lv_event_t *e) {
    auto code=lv_event_get_code(e);
    if (code!=LV_EVENT_SHORT_CLICKED && code!=LV_EVENT_LONG_PRESSED && code!=LV_EVENT_LONG_PRESSED_REPEAT) return;
    int op=(intptr_t)lv_event_get_user_data(e);
    if (op==1 || op==-1) hour=(hour+op+24)%24;
    else minute=(minute+op/2+60)%60;
    refresh(esp_timer_get_time(),true);
    motion(abs(op)==1 ? view.number : view.fraction,op>0 ? 6 : -6,0,shift,115);
}
void action(lv_event_t *e) {
    int64_t now=esp_timer_get_time();
    switch (mode) {
        case Alarm: enabled=!enabled; break;
        case Stopwatch: stopwatch.toggle(now); break;
        case Focus: focus.toggle(now); break;
        case Counter:
            count=std::clamp(count+int((intptr_t)lv_event_get_user_data(e)),0,99999);
            motion(view.number,4,0,shift,120);
            break;
        default: return;
    }
    refresh(now,true);
}
void refresh(int64_t now, bool force) {
    char buf[40];
    auto &v=view;
    if (mode==Scripts) {
        for (int i=0;i<12;i++) {
            auto b=v.script[i];
            if (!b) continue;
            bool active=assistant::script_running(i);
            const char *state=active ? "运行中" : assistant::script_paused(i) ? "已停止" :
                              assistant::script_armed(i) ? "等待触发" : "就绪";
            if (!force && !strcmp(lv_label_get_text(v.status[i]),state)) continue;
            text(v.status[i],state);
            ink(v.status[i],active ? GREEN : MUTED);
            tint(b,active ? RED : NAVY);
            text(lv_obj_get_child(b,0),active ? "停止" : "运行");
        }
        return;
    }
    if (mode==Alarm) {
        snprintf(buf,sizeof(buf),"%02d",hour);
        text(v.number,buf);
        snprintf(buf,sizeof(buf),"%02d",minute);
        text(v.fraction,buf);
        text(lv_obj_get_child(v.action,0),enabled ? "关闭闹钟" : "开启闹钟");
        tint(v.action,enabled ? RED : NAVY);
        text(v.caption,enabled ? "已开启 · 仅响一次" : "长按可连续调节");
        return;
    }
    if (mode==Counter) {
        snprintf(buf,sizeof(buf),"%d",count);
        text(v.number,buf);
        return;
    }
    bool sw=mode==Stopwatch;
    auto &timer=sw ? stopwatch : focus;
    auto elapsed=timer.value(now);
    int sec=sw ? int(elapsed/Second) : int(std::max<int64_t>(0,period()-elapsed+Second-1)/Second);
    if (sw) {
        snprintf(buf,sizeof(buf),".%d",int(elapsed/100000%10));
        text(v.fraction,buf);
    }
    if (sw) lv_arc_set_value(v.arc,int(elapsed/100000%600));
    if (!force && sec==v.last_second) return;
    v.last_second=sec;
    if (sw && sec>=3600) snprintf(buf,sizeof(buf),"%02d:%02d:%02d",sec/3600,sec/60%60,sec%60);
    else snprintf(buf,sizeof(buf),"%02d:%02d",sec/60,sec%60);
    auto font=sw && sec>=3600 ? &lv_font_montserrat_28 : &time_num60;
    if (lv_obj_get_style_text_font(v.number,LV_PART_MAIN)!=font) {
        lv_obj_set_style_text_font(v.number,font,0);
        lv_obj_set_y(v.number,96+(46-font->line_height)/2);
    }
    text(v.number,buf);
    if (!sw) {
        lv_arc_set_value(v.arc,sec);
        text(v.fraction,working ? "25 min" : "5 min");
    }
    text(v.caption,sw ? (timer.running ? "计时中" : elapsed ? "已暂停" : "准备计时") :
                        (working ? "专注时间" : "短休息"));
    if (force) {
        tint(v.action,timer.running ? RED : NAVY);
        text(lv_obj_get_child(v.action,0),timer.running ? "暂停" : elapsed ? "继续" :
              sw ? "开始" : working ? "开始专注" : "开始休息");
    }
}

void scale(lv_event_t *e) {
    auto layer=lv_event_get_layer(e);
    lv_area_t area;
    lv_obj_get_coords(static_cast<lv_obj_t*>(lv_event_get_target(e)),&area);
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.round_start=line.round_end=1;
    for (int i=0;i<60;i++) {
        const bool major=i%5==0;
        int dx=lv_trigo_sin(i*6),dy=-lv_trigo_cos(i*6);
        auto point=[&](int r) {
            lv_point_precise_t p;
            p.x=area.x1+107+((dx*r+16384)>>15);
            p.y=area.y1+107+((dy*r+16384)>>15);
            return p;
        };
        line.p1=point(major ? 94 : 99);
        line.p2=point(102);
        line.width=major ? 3 : 2;
        line.color=lv_color_hex(i==0 ? RED : major ? 0x8F9299 : LINE);
        lv_draw_line(layer,&line);
    }
}
void build() {
    int scroll=view.list ? lv_obj_get_scroll_y(view.list) : 0;
    lv_obj_clean(content);
    view={};
    auto &v=view;
    if (mode==Alarm) {
        box(content,45,10,142,208,PAPER,40);
        box(content,223,10,142,208,PAPER,40);
        for (int op : {1,2,-1,-2}) {
            auto b=button(content,abs(op)==1 ? 57 : 235,op>0 ? 14 : 156,118,57,
                          op>0 ? LV_SYMBOL_UP : LV_SYMBOL_DOWN,nullptr,PAPER,MUTED,&lv_font_montserrat_20);
            lv_obj_add_event_cb(b,adjust,LV_EVENT_ALL,(void*)(intptr_t)op);
        }
        v.number=line(content,"",46,78,140,&aod_num96);
        v.fraction=line(content,"",224,78,140,&aod_num96);
        box(content,200,96,10,10,NAVY,5);
        box(content,200,122,10,10,NAVY,5);
        v.caption=line(content,"",20,222,370,small(),MUTED);
        v.action=button(content,48,254,314,61,"",action);
    } else if (mode==Counter) {
        v.number=line(content,"0",30,47,350,&aod_num96);
        line(content,"累计次数",40,142,330,small(),MUTED);
        button(content,37,227,86,76,"-1",action,SAND,NAVY,&lv_font_montserrat_22,-1);
        button(content,133,201,144,110,"+1",action,NAVY,CREAM,&lv_font_montserrat_40,1);
        button(content,287,227,86,76,"重置",ask,SAND,NAVY,small());
    } else if (mode==Scripts) {
        scripts();
        if (scroll>0) { lv_obj_update_layout(v.list); lv_obj_scroll_to_y(v.list,scroll,LV_ANIM_OFF); }
    } else {
        bool sw=mode==Stopwatch;
        auto arc=v.arc=lv_arc_create(content);
        base(arc);
        lv_obj_clear_flag(arc,LV_OBJ_FLAG_CLICKABLE);
        rect(arc,86,2,238,238);
        lv_arc_set_rotation(arc,270);
        lv_arc_set_bg_angles(arc,0,360);
        lv_arc_set_range(arc,0,sw ? 600 : period()/Second);
        lv_obj_set_style_arc_width(arc,6,0);
        lv_obj_set_style_arc_width(arc,6,LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(arc,lv_color_hex(LINE),0);
        lv_obj_set_style_arc_color(arc,lv_color_hex(RED),LV_PART_INDICATOR);
        lv_obj_set_style_arc_rounded(arc,true,LV_PART_INDICATOR);
        auto dial=box(content,98,14,214,214,PAPER,107);
        lv_obj_add_event_cb(dial,scale,LV_EVENT_DRAW_MAIN,nullptr);
        v.caption=line(content,"",114,55,182,small(),MUTED);
        v.number=line(content,"",105,96,200,&time_num60);
        if (sw) v.fraction=line(content,"",157,156,96,&lv_font_montserrat_28,RED);
        else v.fraction=line(content,"",137,163,136,&lv_font_montserrat_16,MUTED);
        button(content,34,254,126,61,"重置",ask,SAND,NAVY);
        v.action=button(content,172,254,204,61,"",action);
    }
    refresh(esp_timer_get_time(),true);
    if (v.number) motion(v.number,6,0);
    if (mode==Alarm) motion(v.fraction,6,0);
}


void move_marker(void *target, int32_t x) {
    lv_obj_set_x(static_cast<lv_obj_t*>(target),x);
    lv_obj_set_x(selection,5-x);
}
void tab_click(lv_event_t *e) { time_tools::select_mode((intptr_t)lv_event_get_user_data(e)); }
void swipe(lv_event_t *) {
    auto indev=lv_indev_active();
    if (!indev) return;
    auto dir=lv_indev_get_gesture_dir(indev);
    if (dir!=LV_DIR_LEFT && dir!=LV_DIR_RIGHT) return;
    lv_indev_wait_release(indev);
    time_tools::select_mode(int(mode)+(dir==LV_DIR_LEFT ? 1 : -1));
}
} 

namespace time_tools {
void init(pcf85063a_dev_t *device) { rtc=device; }
bool is_open() { return root; }
bool is_busy() { return root || alert; }
void tick() {
    int64_t now=esp_timer_get_time();
    static int64_t last_check=-Second;
    if (rtc && enabled && now-last_check>=Second) {
        last_check=now;
        pcf85063a_datetime_t d={};
        if (pcf85063a_get_time_date(rtc,&d)==ESP_OK && d.hour==hour && d.min==minute && d.sec<2) {
            enabled=false;
            if (root && mode==Alarm) refresh(now,true);
            ring(true);
        }
    }
    if (focus.running && focus.value(now)>=period()) {
        focus={};
        working=!working;
        if (root && mode==Focus) refresh(now,true);
        ring(false);
    }
    if (!front(root)) return;
    if (mode==Stopwatch || mode==Focus) refresh(now);
    if (mode==Scripts && lv_tick_elaps(view.checked_at)>=500) {
        view.checked_at=lv_tick_get();
        refresh(now);
    }
}
void open() {
    if (root) return;
    root=page(close);
    heading=header(root,tabs[mode]);
    content=box(root,0,80,410,320,CREAM);
    auto bar=box(root,25,403,360,66,SAND,33);
    for (int i=0;i<Modes;i++) {
        auto b=button(bar,5+70*i,5,70,56,tabs[i],tab_click,SAND,NAVY,small(),i);
        lv_obj_set_style_bg_opa(b,LV_OPA_TRANSP,0);
    }
    marker=box(bar,5+70*mode,5,70,56,NAVY,28);
    selection=box(marker,-70*mode,0,350,56,NAVY);
    lv_obj_set_style_bg_opa(selection,LV_OPA_TRANSP,0);
    for (int i=0;i<Modes;i++) line(selection,tabs[i],70*i,15,70,small(),CREAM);
    lv_obj_add_event_cb(root,swipe,LV_EVENT_GESTURE,nullptr);
    build();
}
void select_mode(int m) {
    if (!front(root) || m<0 || m>=Modes || m==mode) return;
    mode=Mode(m);
    motion(marker,lv_obj_get_x(marker),5+70*m,move_marker,160);
    text(heading,tabs[m]);
    motion(heading,5,0);
    build();
}
void close() {
    if (!root) return;
    if (confirmation) cancel_confirm();
    lv_obj_delete(root);
    root=nullptr;
    view={};
}
} 
