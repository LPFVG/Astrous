
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "activity.h"
#include "esp_event.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "nvs.h"
#include "relay_ui.h"
#include "messages_ui.h"
#include "script_ui.h"
#include "settings_ui.h"
#include "time_tools.h"
#include "ui_style.h"
#include "wifi_ui.h"

#define CHECK(test) do { if (!(test)) {fprintf(stderr,"FAILED line %d: %s\n",__LINE__,#test); exit(1);} } while (0)
bool paused;
namespace eyeui { void set_paused(bool on) {paused=on;} }
static int wakes,alerts;
namespace haptic { void click(){} void notice(){alerts++;} void alarm(int){} void stop(){} }
static int displayedSteps=-1;
namespace watchface { void set_steps(int n){displayedSteps=n;} }
namespace assistant {
const char *names[12]={"晨间简报","喝水提醒","晚间勿扰","出发去公司","会议准备","记录步数","","","","","",""};
bool active[12]={false,true};
int script_count(){int n=0;for(auto s:names) if (*s) n++;return n;}
int script_id(int i){return i+1;}
const char *script_name(int i){return names[i];}
const char *script_body(int){return R"(ui begin "晨间简报"
ui label "早上好，今天晴。"
ui label "上午十点有一场会议，别忘了带上昨天整理好的项目资料。"
ui button "开始播报" "say 早上好"
ui button "稍后再看" "close"
ui end)";}
bool script_running(int i){return active[i];}
bool script_paused(int){return false;}
bool script_armed(int i){return i==2;}
bool run_script(int i){active[i]=true;if(!i) script_ui::show(i);return true;}
bool stop_script(int i){active[i]=false;return true;}
bool remove_by_slot(int i){names[i]="";return true;}
void finish_script(int i){active[i]=false;}
bool run_inline(const char *cmd){return true;}
}
static uint16_t fb[502][410], buf[20][410];
static unsigned pixels;
static lv_indev_t *dev;
static lv_indev_data_t touch;
static void step(int ms=240) {
    for (int i=0;i<ms;i+=10) { lv_tick_inc(10);lv_timer_handler(); }
    lv_refr_now(nullptr);
}
static void point(int x,int y,bool down) {
    touch.point={x,y};touch.state=down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    lv_indev_read(dev);
}
static void tap(int x,int y) {
    point(x,y,true);step(60);point(x,y,false);step();
}
static void snap(const char *file) {
    char path[128];
    snprintf(path,sizeof(path),"%s.ppm",file);
    FILE *out=fopen(path,"wb");CHECK(out);
    fprintf(out,"P6\n410 502\n255\n");
    for (auto &row:fb) for (int c:row) {
        fputc((c>>11)*255/31,out);fputc(((c>>5)&63)*255/63,out);fputc((c&31)*255/31,out);
    }
    fclose(out);
}
static lv_obj_t *find(lv_obj_t *p,const char *s) {
    if (lv_obj_check_type(p,&lv_label_class) && !strcmp(lv_label_get_text(p),s)) return p;
    for (uint32_t i=0;i<lv_obj_get_child_count(p);i++) if(auto l=find(lv_obj_get_child(p,i),s)) return l;
    return nullptr;
}
static lv_obj_t *shown(const char *s) {return ui::covered()?find(ui::pages.back().root,s):nullptr;}
int main() {
    lv_init();
    auto d=lv_display_create(410,502);
    lv_display_set_color_format(d,LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d,buf,nullptr,sizeof(buf),LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d,[](lv_display_t *d,const lv_area_t *a,uint8_t *data){
        int w=lv_area_get_width(a);
        pixels+=w*lv_area_get_height(a);
        for(int y=a->y1;y<=a->y2;y++,data+=2*w) memcpy(&fb[y][a->x1],data,w*2);
        lv_display_flush_ready(d);
    });
    dev=lv_indev_create();
    lv_indev_set_type(dev,LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(dev,[](lv_indev_t *,lv_indev_data_t *out){*out=touch;});
    wifi_ui::init(nullptr);
    lv_timer_create([](lv_timer_t *){time_tools::tick();},100,nullptr);
    settings_ui::open();step();
    pixels=0;step(1000);printf("Settings idle pixels/s %u\n",pixels);CHECK(!pixels);
    for(int x=332;x>=219;x-=4) {point(x,369,true);step(30);}
    CHECK(!sim_commits);
    point(219,369,false);step();snap("settings");
    CHECK(sim_commits==1 && settings_ui::brightness()<95);
    settings_ui::on_mode([](int mode){settings_ui::sync_mode(mode,mode==2?1800:0);return true;});
    settings_ui::sync_mode(0);
    tap(246,50);step(300);CHECK(shown("陪伴状态"));
    tap(130,148);CHECK(settings_ui::mode()==1);
    tap(130,264);CHECK(settings_ui::mode()==2);step(300);snap("anima_mode");
    settings_ui::sync_mode(2,1);step(1100);CHECK(settings_ui::mode()==0);
    ui::back();step();
    CHECK(!settings_ui::sound_reaction());
    tap(300,446);CHECK(settings_ui::sound_reaction());
    tap(300,446);CHECK(!settings_ui::sound_reaction());
    tap(330,140);CHECK(!wifi_ui::is_enabled());tap(330,140);
    tap(131,139);CHECK(wifi_ui::is_open());
    const char *networks[]={"Studio 5","客厅","Morning Coffee","Library","Workshop","Office","Guest","Home"};
    for(int i=0;i<8;i++) {
        strcpy((char*)sim_aps[i].ssid,networks[i]);
        sim_aps[i].rssi=-48-i*6;
        sim_aps[i].authmode=i==2 ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK;
    }
    sim_event(nullptr,WIFI_EVENT,WIFI_EVENT_SCAN_DONE,nullptr);
    step();snap("wifi");
    tap(140,222);snap("keyboard");CHECK(shown("连接"));
    tap(63,50);CHECK(wifi_ui::is_open() && paused && !shown("连接"));
    point(150,421,true);step(60);point(150,322,true);step(60);point(150,233,true);step(100);point(150,233,false);step(700);
    snap("wifi_scroll");CHECK(!shown("连接"));
    tap(143,228);CHECK(shown("连接"));
    tap(62,50);CHECK(!shown("连接"));
    ui::back();step();CHECK(!wifi_ui::is_open() && paused);
    relay_ui::init([](bool on){relay_ui::update(on,on ? "正在启动" : "已关闭","");},
                   [](int code,bool yes){CHECK(code==529610 && yes);});
    tap(160,223);
    CHECK(shown("开启中继"));
    tap(200,419);CHECK(shown("正在启动"));
    relay_ui::update(true,"蓝牙不可用","蓝牙控制器内存不足");step();CHECK(shown("蓝牙不可用"));
    relay_ui::update(true,"可被发现","打开 Astrous Phone，\n在设备连接中点扫描手表。");step();snap("relay");
    relay_ui::pairing(529610);step();snap("pair");tap(271,410);
    relay_ui::update(true,"中继在线","语音和对话由手机转发。\n返回表盘后继续运行。",true);
    step();snap("connected");CHECK(shown("中继在线"));
    tap(60,52);tap(60,52);CHECK(!paused && relay_ui::enabled());
    messages_ui::init([]{wakes++;});
    lv_timer_create([](lv_timer_t*){ messages_ui::tick(); },100,nullptr);
    messages_ui::open();step(450);snap("empty_inbox");
    auto envelope=shown(LV_SYMBOL_ENVELOPE);
    CHECK(envelope);
    lv_area_t bounds;
    lv_obj_get_coords(envelope,&bounds);
    CHECK(abs(bounds.x1+bounds.x2-409)<=2);
    ui::back();step();
    messages_ui::post("QQ","设计组","新的表盘已经同步到仓库了。","10:18");
    CHECK(wakes==1 && alerts==1 && shown("设计组"));
    step(6400);CHECK(!paused && messages_ui::unread()==1);
    messages_ui::post("微信","林小满","我在楼下咖啡店等你，还是靠窗的老位置。","10:23");
    step(350);snap("notice");CHECK(shown("林小满"));
    tap(248,410);snap("detail");CHECK(shown("消息详情") && messages_ui::unread()==1);
    ui::back();step();CHECK(!paused);
    messages_ui::post("日历","设计评审","会议将在 15 分钟后开始，地点在三楼会议室。","10:28");
    step();CHECK(shown("日历"));snap("calendar");tap(104,410);
    settings_ui::open();step();snap("settings_link");
    tap(342,49);snap("inbox");CHECK(shown("通知记录") && messages_ui::unread()==2);
    tap(150,150);CHECK(shown("消息详情"));ui::back();step();
    tap(342,48);CHECK(shown("清空消息？"));tap(280,400);
    CHECK(messages_ui::unread()==0);ui::back();step();
    messages_ui::post("下载管理","文件下载","10%","10:31",45);
    CHECK(shown("10%") && wakes==4 && alerts==4);
    messages_ui::post("下载管理","文件下载","60%","10:31",45,true);
    CHECK(shown("60%") && wakes==4 && alerts==4 && messages_ui::unread()==1);
    step();tap(248,410);
    messages_ui::post("下载管理","文件下载","90%","10:31",45);
    CHECK(shown("90%") && messages_ui::unread()==0);
    messages_ui::post("Gmail","New message","Mail","10:32");
    CHECK(shown("Gmail") && wakes==5 && alerts==5);
    step();tap(248,410);CHECK(shown("Mail"));ui::back();step();
    CHECK(shown("设置"));
    messages_ui::open();step();CHECK(shown("通知记录") && shown("Gmail") && shown("下载管理"));
    tap(342,48);tap(280,400);CHECK(shown("还没有消息"));ui::back();step();
    messages_ui::post("下载管理","文件下载","99%","10:31",45,true);
    CHECK(wakes==5 && alerts==5 && messages_ui::unread()==0 && shown("设置"));
    tap(150,223);tap(212,428);CHECK(!relay_ui::enabled());
    ui::back();ui::back();step();CHECK(!paused);
    time_tools::open();step();snap("alarm");
    tap(290,116);CHECK(shown("01"));
    tap(290,260);CHECK(shown("00"));
    time_tools::init(reinterpret_cast<pcf85063a_dev_t*>(1));
    tap(210,364);step(1100);snap("ring");CHECK(shown("停止响铃"));tap(210,422);
    point(132,432,true);step(60);point(132,432,false);
    for (int frame=0;frame<=10;frame++) {
        char name[32];snprintf(name,sizeof(name),"switch_%02d",frame);
        step(20);snap(name);
    }
    snap("stopwatch");
    auto start=shown("开始");CHECK(start);
    tap(263,361);step(1190);CHECK(start==shown("暂停"));
    pixels=0;step(1000);printf("Running stopwatch pixels/s %u\n",pixels);CHECK(pixels<410*502);
    snap("stopwatch_run");
    tap(263,361);CHECK(start==shown("继续"));
    pixels=0;step(1000);printf("Paused stopwatch pixels/s %u\n",pixels);CHECK(!pixels);
    point(320,221,true);step(50);point(222,221,true);step(50);point(109,221,true);step(50);point(109,221,false);step();
    snap("focus");CHECK(shown("开始专注"));
    tap(261,356);lv_tick_inc(385000);step();snap("focus_run");
    tap(65,50);CHECK(!paused);
    lv_tick_inc(1120000);step();CHECK(shown("专注完成"));snap("complete");ui::back();
    time_tools::open();step();CHECK(shown("开始休息"));
    tap(273,436);for(int i=0;i<12;i++) tap(200,332);
    CHECK(shown("12"));snap("count");
    tap(80,340);CHECK(shown("11"));tap(314,340);CHECK(shown("清空计数？"));
    ui::back();step();CHECK(shown("11"));
    tap(345,435);snap("scripts");CHECK(shown("晨间简报"));
    tap(270,130);snap("script");CHECK(script_ui::is_open());
    auto cancel=shown("稍后再看");CHECK(cancel);
    lv_obj_scroll_to_view(cancel,LV_ANIM_OFF);step();
    lv_area_t a;lv_obj_get_coords(cancel,&a);tap(195,(a.y1+a.y2)/2);
    CHECK(!script_ui::is_open() && paused);
    tap(342,130);snap("delete");CHECK(shown("删除脚本？"));
    tap(130,416);CHECK(assistant::script_count()==6);tap(342,130);tap(270,408);
    CHECK(assistant::script_count()==5);
    ui::back();CHECK(!paused);
    for (int i=0;i<25;i++) {
        time_tools::open();time_tools::select_mode(i%5);step(30);time_tools::close();
        settings_ui::open();wifi_ui::open();ui::back();ui::back();step(20);
        CHECK(!ui::covered() && !paused);
    }
    
    auto walk=[](int n) {
        for(int i=0;i<n*20;++i) {
            lv_tick_inc(33);
            activity::sample(0,0,i%20<6 ? 1.5f : 1.f);
        }
    };
    auto rtc=reinterpret_cast<pcf85063a_dev_t*>(1);
    activity::init(rtc);
    const int before=sim_commits;
    walk(10);
    CHECK(displayedSteps==0);
    activity::tick();
    CHECK(displayedSteps==10 && activity::steps()==10 && sim_commits==before);
    sim_fail_daily=true;
    lv_tick_inc(5500);activity::tick();
    CHECK(sim_commits==before);
    sim_fail_daily=false;
    lv_tick_inc(5500);activity::tick();
    CHECK(sim_commits==before+1);
    activity::init(rtc);
    CHECK(displayedSteps==10);
    sim_rtc_day=0; 
    activity::tick();CHECK(displayedSteps==10);
    activity::init(rtc);
    walk(6);activity::tick();CHECK(displayedSteps==6);
    sim_rtc_day=17;
    activity::tick();CHECK(displayedSteps==16);
    walk(5); 
    sim_rtc_day=18;
    activity::tick();CHECK(displayedSteps==0);
    activity::init(rtc);CHECK(displayedSteps==0);
    lv_tick_inc(2999000);walk(8);activity::tick();
    CHECK(!activity::is_busy() && activity::sedentary_minutes()==0 && displayedSteps==8);
    lv_tick_inc(3001000);activity::tick();CHECK(activity::is_busy());step();snap("activity");
    walk(6);activity::tick();CHECK(!activity::is_busy() && !ui::covered());
    CHECK(!paused);
    puts("Tools UI checks passed");
}
