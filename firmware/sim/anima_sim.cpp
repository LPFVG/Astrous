
#include "anima_ui.h"
#include "anima_sense.h"
#include "watch_face.h"
#include "eye_ui.h"
#include "eye_raster.h"
#include "reply_ui.h"
#include "cJSON.h"
#include <cassert>
#include <cstring>
#include <cstdio>
#include <string>
#include <vector>

static std::vector<std::string> messages;
static bool reading=false,visible=true,hearing=true,chargingNow=false;
static int recordings=0;
namespace activity {int steps(){return 4200;} int sedentary_minutes(){return 12;} bool is_busy(){return false;}}
namespace time_tools {bool is_busy(){return false;}}
namespace messages_ui {int unread(){return 3;}}
namespace battery {int percent(){return 87;} bool charging(){return chargingNow;}}
namespace haptic {
int clicks=0;
uint32_t until=0;
void click(){++clicks;until=lv_tick_get()+35;}
bool motor_on(){return lv_tick_get()<until;}
}
namespace settings_ui {int state=-1;int mode(){return state;}void sync_mode(int n,int){state=n;}int brightness(){return 70;}bool sound_reaction(){return hearing;}}
namespace voice_ui {
bool is_running(){return true;}
bool listen_once(){recordings++;eyeui::set_state(eyeui::ST_LISTEN);return true;}
}
namespace chat_ui {
bool send_anima(const char* s){messages.emplace_back(s);return true;}
}
namespace chat_ui {
bool is_busy(){return reading;}
void set_voice_status(const char*){}
bool present_story(const char *text,int face){
    auto tag=std::string("[")+eyeui::motion::spec(eyeui::Expr(face)).name+"]";
    reply_ui::start(watchface::answer_layer(),tag+text,lv_tick_get());
    reading=true;return true;
}
}
static lv_indev_t *dev;
static lv_indev_data_t contact;
static uint32_t pixels[502][410];
static uint8_t drawbuf[410*502*4];
static void step(int ms){
    for(int i=0;i<ms;i+=10){
        lv_tick_inc(10);lv_timer_handler();
        if(reading&&!reply_ui::update(lv_tick_get())){
            reading=false;eyeui::set_state(eyeui::ST_ARMED);
        }
        anima_ui::reflex_tick(visible);
        anima_ui::tick();
    }
    lv_refr_now(nullptr);
}
static void snapshot(const char *path){
    auto out=fopen(path,"wb");assert(out);
    fprintf(out,"P6\n410 502\n255\n");
    for(auto &row:pixels)for(auto c:row){fputc(c>>16,out);fputc(c>>8,out);fputc(c,out);}
    fclose(out);
}
static void tap(int x,int y){
    contact.point={x,y};
    contact.state=LV_INDEV_STATE_PRESSED;lv_indev_read(dev);step(70);
    contact.state=LV_INDEV_STATE_RELEASED;lv_indev_read(dev);step(80);
}
static bool sent(const char *type){
    for(auto &s:messages)if(s.find(type)!=std::string::npos)return true;
    return false;
}
int main(){
    int16_t samples[4*256]{};
    for(int i=0;i<254;i++){
        samples[i*4]=samples[(i+2)*4+2]=int16_t((i*1171*i+835*i)%1024);
        samples[i*4+1]=samples[i*4];
    }
    auto curve=anima_ui::correlate(samples,256);
    assert(std::max_element(curve.begin(),curve.end())==curve.begin()+6 && curve[6]>250);
    
    anima_ui::StereoReflex r;
    auto prime=[&](){r={};assert(!r.update(4,4,{}));};
    prime();assert(!r.update(65,20,curve) && !r.update(4,4,{}));
    prime();assert(!r.update(65,4,curve) && !r.update(4,42,{}) && !r.update(4,4,{}));
    prime();assert(!r.update(4,65,curve) && !r.update(4,4,{}));
    prime();assert(!r.update(255,4,curve) && !r.update(4,4,{}));
    prime();assert(!r.update(65,4,curve) && r.update(65,4,curve)<0 && !r.update(65,4,curve));
    assert(!r.update(4,4,{}) && !r.update(4,65,{}) && r.update(4,4,{})>0);
    lv_init();
    auto d=lv_display_create(410,502);
    lv_display_set_color_format(d,LV_COLOR_FORMAT_ARGB8888);
    lv_display_set_buffers(d,drawbuf,nullptr,sizeof(drawbuf),LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d,[](lv_display_t *d,const lv_area_t *a,uint8_t *data){
        auto stride=4*lv_area_get_width(a);
        for(int y=a->y1;y<=a->y2;++y,data+=stride)memcpy(&pixels[y][a->x1],data,stride);
        lv_display_flush_ready(d);
    });
    dev=lv_indev_create();lv_indev_set_type(dev,LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(dev,[](lv_indev_t*,lv_indev_data_t *out){*out=contact;});
    watchface::init();eyeui::init();watchface::init_foreground();
    watchface::set_time(10,9,30);watchface::set_battery(87);watchface::set_steps(4200);
    eyeui::set_state(eyeui::ST_ARMED);anima_ui::enable(true,true);auto mode=[](int n){
        auto state=cJSON_CreateObject();
        cJSON_AddNumberToObject(state,"mode",n);cJSON_AddNumberToObject(state,"seconds",n==2?1800:0);
        anima_ui::sync_mode(state);cJSON_Delete(state);
    };
    mode(2);step(800);
    anima_ui::sample_audio(950,950,samples,256);anima_ui::sample_motion(0,0,1,10);
    step(200);assert(messages.back().size()==60);printf("%s\n",messages.back().c_str());
    auto a=cJSON_Parse(R"({"type":"aw_act","t":990,"active":true,"buzz":true,"caption":"咦，第三下去哪了？","p":[[14,1900,0,-3]]})");
    mode(0);anima_ui::receive(a);assert(haptic::clicks==0);
    mode(1);anima_ui::receive(a);assert(haptic::clicks==0);
    mode(2);anima_ui::receive(a);cJSON_Delete(a);step(540);
    assert(haptic::clicks==1&&!sent("aw_more")&&!recordings);snapshot("invitation.ppm");
    tap(125,430);assert(sent("aw_more")&&!recordings);
    auto b=cJSON_Parse(R"({"type":"aw_story","t":990,"n":0,"caption":"刚才那两下挨得很近，我还在等第三下呢。你是在打拍子吗？","p":[[14,1900,0,-2]]})");
    anima_ui::story(b);cJSON_Delete(b);
    assert(reading && sent("aw_seen"));step(1900);snapshot("story.ppm");
    step(3100);assert(!reading&&!recordings);snapshot("continue.ppm");
    tap(129,418);assert(recordings==1);
    anima_ui::transcript("其实在修键盘。");
    assert(sent("aw_reply")&&sent("其实在修键盘。"));
    auto c=cJSON_Parse(R"({"type":"aw_story","t":990,"n":1,"caption":"哪个键不听话了呀？","p":[[22,1900,0,-3]]})");
    anima_ui::story(c);cJSON_Delete(c);
    assert(reading);step(3800);tap(285,418);assert(sent("aw_cancel"));
    step(500);
    auto buzz=cJSON_CreateObject();
    cJSON_AddNumberToObject(buzz,"t",lv_tick_get());
    cJSON_AddTrueToObject(buzz,"active");
    cJSON_AddTrueToObject(buzz,"buzz");
    anima_ui::receive(buzz);step(100);anima_ui::receive(buzz);
    assert(haptic::clicks==2);
    cJSON_Delete(buzz);
    mode(1);
    auto last=messages.size();step(1600);assert(messages.size()==last);
    lv_obj_t *left=nullptr;
    for(int i=0;auto *canvas=lv_obj_get_child_by_type(lv_screen_active(),i,&lv_canvas_class);++i){
        if(lv_canvas_get_image(canvas)->header.w==eyeui::raster::size){left=canvas;break;}
    }
    assert(left);
    auto offset=[&](){lv_obj_update_layout(lv_screen_active());return lv_obj_get_x(left)+eyeui::raster::size/2-158;};
    eyeui::set_paused(true);eyeui::set_paused(false);step(150);
    auto frame=[](int a,int b){anima_ui::sample_audio(64*a,64*b,nullptr,0);step(30);};
    auto noise=[&](int a,int b){frame(2,2);frame(a,b);frame(2,2);step(160);};
    chargingNow=true;
    noise(78,2);assert(offset() < -15); 
    anima_ui::enable(false);
    noise(2,78);assert(offset() > 15); 
    step(610);assert(abs(offset())<4);
    noise(80,30);assert(abs(offset())<4);
    visible=false;step(20);noise(2,78);assert(abs(offset())<4);
    visible=true;hearing=false;step(20);noise(78,2);assert(abs(offset())<4);
    hearing=true;haptic::click();step(20);noise(2,78);assert(abs(offset())<4);
    assert(messages.size()==last && haptic::clicks==3);
    puts("Local gaze, stereo rejection, quiet, charging, offline, hidden, muted and motor passed.");
    puts("Anima invitation, consent, two turns, speech and dismissal passed.");
}
