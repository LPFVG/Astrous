
#include "anima_ui.h"
#include "anima_sense.h"
#include "messages_ui.h"
#include "time_tools.h"
#include <mutex>
#include "activity.h"
#include "bsp/esp-bsp.h"
#include "battery.h"

#include "chat_ui.h"
#include "haptic.h"
#include "settings_ui.h"
#include "ui_style.h"
#include "voice_ui.h"
#include "cJSON.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>

namespace anima_ui {
namespace {
std::atomic<bool> enabled{false},meter{false},sampling{false};
std::atomic<int> peak[2]{},movement{-1},rotation{-1},axes[3]{};
std::mutex audioLock;
Correlation correlation{};
std::atomic<bool> listening{false};
StereoReflex reflex;
int turn=0;
int loudest=0;
std::atomic<bool> extended{false};
bool ownPulse=false;
uint32_t sent=0,shown=0,lastAction=0,lastMotor=0,started=0;
int event=0;
bool active=false;
enum class Stage { Idle, Generating, Reading, Continue, Listening };
Stage stage=Stage::Idle;
uint32_t stageAt=0;
int roundNo=0,choice=0;
bool sendTurn(const char *type,const char *text=nullptr) {
    auto root=cJSON_CreateObject();
    if(!root)return false;
    cJSON_AddStringToObject(root,"type",type);
    cJSON_AddNumberToObject(root,"t",lastAction);
    cJSON_AddNumberToObject(root,"n",roundNo);
    if(text)cJSON_AddStringToObject(root,"text",text);
    char *json=cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    bool sentOk=json&&chat_ui::send_anima(json);
    cJSON_free(json);
    return sentOk;
}
lv_obj_t *card=nullptr;
void maximum(std::atomic<int>& slot,int n) {
    int old=slot.load();
    while (n>old && !slot.compare_exchange_weak(old,n)) {}
}
bool available() {
    return enabled && !ui::covered() && !chat_ui::is_busy() && (!haptic::motor_on() || (ownPulse && lv_tick_get()-shown<100))
        && eyeui::state()==eyeui::ST_ARMED && !battery::charging() && battery::percent()>=20;
}
void clear() {
    if (card) { lv_obj_delete(card);card=nullptr; }
    if (shown) eyeui::play(nullptr,0);
    shown=0;active=false;ownPulse=false;
}
void finish(bool cancel=true) {
    if(cancel&&stage!=Stage::Idle)sendTurn("aw_cancel");
    if(stage==Stage::Generating && eyeui::state()==eyeui::ST_THINK && !chat_ui::is_busy())
        eyeui::set_state(eyeui::ST_ARMED);
    clear();choice=0;stage=Stage::Idle;
}
void generating() {
    clear();stage=Stage::Generating;stageAt=lv_tick_get();
    eyeui::set_state(eyeui::ST_THINK);
    chat_ui::set_voice_status("");
}
void rate(lv_event_t *ev) {
    choice=(intptr_t)lv_event_get_user_data(ev);
    if(card)lv_obj_add_flag(card,LV_OBJ_FLAG_HIDDEN);
}
bool allowed(int face) {
    switch(face){
    case 1:case 4:case 8:case 9:case 10:case 11:case 14:case 17:case 20:case 22:case 24:case 27:return true;
    default:return false;
    }
}
}
void sample_motion(float ax,float ay,float az,float spin) {
    if (!sampling) return;
    if(extended){
        auto scale=[](float a){return std::clamp(int(a*64)+128,0,255);};
        axes[0]=scale(ax);axes[1]=scale(ay);axes[2]=scale(az);
        if(spin>=0)maximum(rotation,std::min(254,int(spin/2)));
    }
    float deviation=fabsf(sqrtf(ax*ax+ay*ay+az*az)-1.f);
    maximum(movement,std::min(254,int(deviation*255)));
}
void sample_audio(int first,int second,const int16_t *pcm,int frames) {
    const bool local=listening, upload=meter;
    if(!upload && !local)return;
    const int level=std::max(first,second);
    const int a=std::min(255,first/64),b=std::min(255,second/64);
    Correlation c{};
    if((extended && upload && level>=256) || (local && std::max(a,b)>10 && std::min(a,b)>=4))
        c=correlate(pcm,frames);
    std::lock_guard<std::mutex> guard(audioLock);
    if(local && listening){
        if(int x=reflex.update(a,b,c))turn=x;
    }
    if(!upload || !meter)return;
    if(level>loudest){loudest=level;correlation=c;}
    maximum(peak[0],a);
    maximum(peak[1],b);
}


void reflex_tick(bool visible) {
    static uint32_t motorAt=0,previousTick=0;
    const uint32_t now=lv_tick_get();
    const bool stalled=now-previousTick>180;
    previousTick=now;
    if(haptic::motor_on())motorAt=now;
    const bool on=visible && eyeui::state()==eyeui::ST_ARMED &&
        settings_ui::sound_reaction() && voice_ui::is_running() && now-motorAt>=320;
    if(!on && !listening)return;
    int x=0;
    {
        std::lock_guard<std::mutex> guard(audioLock);
        if(!on || stalled || !listening)reflex={};
        else x=turn;
        turn=0;
        listening=on;
    }
    if(x || !on || stalled)eyeui::sound_glance(x);
}
void sync_mode(cJSON *frame){
    auto mode=cJSON_GetObjectItemCaseSensitive(frame,"mode");
    auto seconds=cJSON_GetObjectItemCaseSensitive(frame,"seconds");
    if(!enabled || !cJSON_IsNumber(mode) || !cJSON_IsNumber(seconds))return;
    settings_ui::sync_mode(mode->valueint,seconds->valueint);
    sampling=settings_ui::mode()==0 || settings_ui::mode()==2;
    if(!sampling){
        meter=false;event=0;finish(false);
        std::lock_guard<std::mutex> guard(audioLock);
        movement=rotation=-1;peak[0]=peak[1]=0;loudest=0;correlation={};
    }
    else if(settings_ui::mode()!=2 && active)clear();
}
void enable(bool on,bool v2) {
    if (on==enabled && extended==(on&&v2)) return;
    extended=on&&v2;
    settings_ui::sync_mode(-1);
    enabled=on;sampling=meter=false;
    finish(false);event=0;sent=lastAction=0;started=lv_tick_get();
    std::lock_guard<std::mutex> guard(audioLock);
    movement=rotation=-1;peak[0]=peak[1]=0;loudest=0;correlation={};
}
bool dismiss(){
    if(stage==Stage::Continue||stage==Stage::Generating){finish();return true;}
    if(!active)return false;
    event=4;clear();return true;
}
void contact(bool stroke) {
    if (!sampling || event>=3 || active || stage!=Stage::Idle) return;
    event=stroke?2:1;
}
void tick() {
    if (!enabled || settings_ui::mode()<0) return;
    if(settings_ui::mode()!=2 && active)clear();
    if(settings_ui::mode()==1){meter=false;return;}
    const uint32_t now=lv_tick_get();
    const bool ready=available();
    if (choice) {
        int which=choice;choice=0;
        if(which==3 && ready && active) {
            event=0;roundNo=0;
            if(sendTurn("aw_more"))generating();
            else {finish();chat_ui::set_voice_status("发送失败");}
        } else if(which==4) {event=4;clear();}
        else if(which==6 && ready && stage==Stage::Continue && voice_ui::listen_once()){
            clear();stage=Stage::Listening;stageAt=now;
        } else {
            finish();
            if(which==6)chat_ui::set_voice_status("语音暂不可用");
        }
    }
    if(stage==Stage::Generating){
        if(ui::covered()||eyeui::state()!=eyeui::ST_THINK||chat_ui::is_busy())finish();
        else if(now-stageAt>21000){finish();chat_ui::set_voice_status("这次没想好");}
    }else if(stage==Stage::Reading && !chat_ui::is_busy()){
        if(!ready){finish();}
        else{
            stage=Stage::Continue;stageAt=now;eyeui::note_touch();
            card=ui::box(lv_layer_top(),48,391,314,63,ui::PAPER,31);
            ui::button(card,7,7,165,49,"接着说",rate,ui::NAVY,ui::CREAM,ui::body(),6);
            ui::button(card,180,7,127,49,"聊到这",rate,ui::SAND,ui::NAVY,ui::body(),7);
            ui::motion(card,5,0);
        }
    }else if(stage==Stage::Continue && (!ready || now-stageAt>9000))finish();
    else if(stage==Stage::Listening && (now-stageAt>52000 ||
            (now-stageAt>1100 && eyeui::state()==eyeui::ST_ARMED && !chat_ui::is_busy())))finish();
    if (shown && (!ready || now-shown>=4000 || event==3 || event==4)) clear();
    if (haptic::motor_on()) lastMotor=now;
    const bool armed=eyeui::state()==eyeui::ST_ARMED;
    const bool blocked=ui::covered() || chat_ui::is_busy() ||
        (!armed && eyeui::state()!=eyeui::ST_IDLE);
    const bool audio=settings_ui::sound_reaction() && voice_ui::is_running() && !blocked;
    meter=audio;
    if (now-sent<(armed&&!blocked?200u:1000u))return;
    auto dev=bsp_display_get_input_dev();
    bool touching=dev&&lv_indev_get_state(dev)==LV_INDEV_STATE_PRESSED;
    int flags=armed | (blocked<<1) | (battery::charging()<<2) | (audio<<3) |
              ((now-lastMotor<320)<<4) | (touching<<5);
    int a,b,m=movement.exchange(-1),spin=rotation.exchange(-1);
    Correlation corr;
    {
        std::lock_guard<std::mutex> guard(audioLock);
        a=peak[0].exchange(0);b=peak[1].exchange(0);
        corr=correlation;loudest=0;correlation={};
    }
    if (!audio || blocked || now-lastMotor<320) {a=b=0;corr={};}
    char line[65];
    int n=snprintf(line,sizeof(line),R"({"type":"aw","t":%lu,"d":[%d,%d,%d,%d,%d,%d,%d]})",
        (unsigned long)now,flags,std::clamp(battery::percent(),0,100),a,b,
        m<0?255:m,activity::steps()&255,event);
    if(extended){
        uint8_t raw[30]{};
        for(int i=0;i<4;++i)raw[i]=now>>(8*i);
        raw[4]=flags;raw[5]=std::clamp(battery::percent(),0,100);
        raw[6]=a;raw[7]=b;raw[8]=m<0?255:m;
        const int steps=activity::steps();
        raw[9]=steps&255;raw[10]=event;
        std::copy(corr.begin(),corr.end(),raw+11);
        {
            for(int i=0;i<3;++i)raw[20+i]=axes[i];
            raw[23]=spin<0?255:spin;raw[24]=(steps>>8)&255;
            raw[25]=std::clamp(activity::sedentary_minutes(),0,255);
            raw[26]=std::clamp(messages_ui::unread(),0,255);
            raw[27]=std::clamp(settings_ui::brightness(),0,100);
            raw[28]=int(activity::is_busy()) | (int(time_tools::is_busy())<<1);
            raw[29]=(steps>>16)&255;
        }
        char encoded[41];pack(raw,encoded);
        n=snprintf(line,sizeof(line),R"({"type":"aw","b":"%s"})",encoded);
    }
    sent=now;
    if (n>0 && n<=63 && chat_ui::send_anima(line))event=0;
}
void receive(cJSON *frame) {
    if(settings_ui::mode()<0||settings_ui::mode()==1||!available()||active||stage!=Stage::Idle||event==3||event==4)return;
    auto field=[frame](const char* k){return cJSON_GetObjectItemCaseSensitive(frame,k);};
    auto stamp=field("t"),poses=field("p");
    if(!cJSON_IsNumber(stamp)||!(stamp->valuedouble>=1&&stamp->valuedouble<=4294967295.0))return;
    uint32_t t=uint32_t(stamp->valuedouble),now=lv_tick_get();
    const bool proactive=cJSON_IsTrue(field("active"));
    if(proactive && settings_ui::mode()!=2)return;
    if(int32_t(t-started)<0 || (lastAction&&int32_t(t-lastAction)<=0) ||
       now-t>(proactive?1200u:680u))return;
    const int count=cJSON_GetArraySize(poses);
    const bool buzz=proactive && cJSON_IsTrue(field("buzz"));
    if ((poses&&!cJSON_IsArray(poses))||count>3||(!proactive && count<1))return;
    const bool sound=cJSON_IsTrue(field("sound"));
    eyeui::Cue cues[3];int total=0;
    for(int i=0;i<count;++i){
        auto row=cJSON_GetArrayItem(poses,i);
        if(!cJSON_IsArray(row)||cJSON_GetArraySize(row)!=4)return;
        int v[4];
        for(int j=0;j<4;++j){
            auto cell=cJSON_GetArrayItem(row,j);
            if(!cJSON_IsNumber(cell)||cell->valuedouble!=cell->valueint)return;
            v[j]=cell->valueint;
        }
        if(!allowed(v[0])||v[1]<100||v[1]>2000||v[2]<-26||v[2]>26||v[3]<-16||v[3]>16)return;
        total+=v[1];
        cues[i]={eyeui::Expr(v[0]),uint32_t(v[1]),sound?0:v[2],sound?0:v[3]};
    }
    if(total>2000)return;
    const char *text=cJSON_GetStringValue(field("caption"));
    if(text && (!proactive || strlen(text)>56 || std::count_if(text,text+strlen(text),[](unsigned char c){return (c&0xc0)!=0x80;})>14 ||
       strpbrk(text,"[]{}<>/.:;\\\r\n\t")))return;
    if(!count&&!buzz&&(!text||!*text))return;
    clear();
    shown=now;lastAction=t;active=proactive;
    if(count)eyeui::play(cues,count);
    if(buzz){ownPulse=true;haptic::click();}
    if(!active)return;
    event=5;
    if(!text||!*text)return;
    card=ui::box(lv_layer_top(),31,374,348,84,ui::PAPER,24);
    ui::line(card,text,6,1,336);
    ui::button(card,22,35,160,44,"愿意了解",rate,ui::NAVY,ui::CREAM,ui::body(),3);
    ui::button(card,192,35,134,44,"先安静",rate,ui::SAND,ui::NAVY,ui::body(),4);
    ui::motion(card,5,0);
    eyeui::note_touch();
}

void story(cJSON *frame) {
    if(!enabled||stage!=Stage::Generating||ui::covered()||eyeui::state()!=eyeui::ST_THINK)return;
    auto field=[frame](const char* key){return cJSON_GetObjectItemCaseSensitive(frame,key);};
    auto t=field("t"),n=field("n");
    if(!cJSON_IsNumber(t)||t->valuedouble!=lastAction||!cJSON_IsNumber(n)||n->valuedouble!=roundNo)return;
    const char *text=cJSON_GetStringValue(field("caption"));
    auto face=cJSON_GetArrayItem(cJSON_GetArrayItem(field("p"),0),0);
    if(!text || !*text || strlen(text)>720 || strpbrk(text,"[]{}<>/.:;\\\r\n\t") ||
       !cJSON_IsNumber(face) || !allowed(face->valueint) ||
       !chat_ui::present_story(text,face->valueint)) {
        finish();chat_ui::set_voice_status("这次没想好");return;
    }
    if(!sendTurn("aw_seen")){finish();return;}
    stage=Stage::Reading;
    ++roundNo;
}

void transcript(const char *text) {
    
    if(stage==Stage::Listening && enabled && !ui::covered() && sendTurn("aw_reply",text)){
        generating();return;
    }
    finish();eyeui::set_state(eyeui::ST_ARMED);chat_ui::set_voice_status("这次没接上");
}
}
