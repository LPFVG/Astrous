#include "eye_ui.h"
#include "reply_ui.h"
#include <algorithm>
#include <cmath>
#include "watch_face.h"
#include "eye_raster.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
constexpr int W=410,H=502;
uint32_t fb[W*H];
uint8_t drawbuf[W*H*4];
void flush(lv_display_t *display,const lv_area_t *area,uint8_t *px) {
    int w=lv_area_get_width(area),h=lv_area_get_height(area);
    const bool rgb565=lv_display_get_color_format(display)==LV_COLOR_FORMAT_RGB565;
    for (int y=0;y<h;y++) {
        auto *out=fb+(y+area->y1)*W+area->x1;
        if (!rgb565) memcpy(out,px+y*w*4,w*4);
        else for (int x=0;x<w;x++) {
            uint16_t v;
            memcpy(&v,px+2*(y*w+x),2);
            out[x]=0xff000000u|((v&0xf800)<<8)|((v&0x7e0)<<5)|((v&31)<<3);
        }
    }
    lv_display_flush_ready(display);
}
}

static void require(bool ok,const char *why) {
    if (!ok) { fprintf(stderr,"%s\n",why); std::exit(1); }
}

static void integration_test() {
    using namespace eyeui;
    auto advance=[](int ms) {
        while (ms>0) {
            int step=ms<16 ? ms : 16;
            lv_tick_inc(step);
            tick();
            ms-=step;
        }
    };
    lv_obj_t *left=nullptr;
    for (int i=0;auto *canvas=lv_obj_get_child_by_type(lv_screen_active(),i,&lv_canvas_class);i++) {
        if (lv_canvas_get_image(canvas)->header.w==raster::size) { left=canvas; break; }
    }
    require(left,"missing eye canvas");
    lv_obj_t *dial=nullptr;
    for (int i=0;auto *c=lv_obj_get_child_by_type(lv_screen_active(),i,&lv_canvas_class);i++) {
        if (lv_canvas_get_image(c)->header.w==W) { dial=c; break; }
    }
    require(dial,"missing index layer");
    auto *mask=static_cast<const uint8_t *>(lv_canvas_get_buf(dial));
    
    for (int y=0;y<H;y++) for (int x=0;x<W;x++) {
        float dx=std::max(0.f,fabsf(x+.5f-W/2)-(W/2-104));
        float dy=std::max(0.f,fabsf(y+.5f-H/2)-(H/2-104));
        if (hypotf(dx,dy)>90) require(mask[y*W+x]<49,"dial crosses 14px safety margin");
    }
    for (int i=0;i<60;i++) {
        float a=i*.10471975512f;
        int length=0;
        for (int r=320;r>=168;r--) {
            int x=int(205+r*sinf(a)),y=int(251-r*cosf(a));
            if (x<0 || x>=W || y<0 || y>=H) continue;
            if (mask[y*W+x]>(i%5 ? 48 : 138)) ++length;
            else if (length>=3) break;
            else length=0;
        }
        if (abs(length-(i%5 ? 15 : 21))>2) fprintf(stderr,"mark %d length=%d\n",i,length);
        require(abs(length-(i%5 ? 15 : 21))<=2,"minute mark off-axis or wrong length");
    }
    puts("60 radial indices and major/minor contrast passed.");
    auto area=[left]() {
        auto buf=static_cast<const uint32_t *>(lv_canvas_get_buf(left));
        int total=0;
        for (int i=0;i<raster::size*raster::size;i++) total+=int((buf[i]>>24)>128);
        return total;
    };
    set_state(ST_ARMED);
    advance(500);
    int normal=area();
    require(normal>3100 && normal<3700,"unexpected neutral silhouette");
    const Cue greeting[]={{EX_HAPPY,520,0,-2},{EX_CURIOUS,500,10,-4}};
    play(greeting,2);
    advance(370);
    require(area()<1400,"remote smile missing");
    advance(550);
    require(area()>2900,"second cue did not open eyes");
    advance(450);
    require(abs(area()-normal)<110,"remote pose expired incorrectly");
    play(greeting,2);
    advance(240);
    set_state(ST_LISTEN);advance(300);
    require(area()>2800,"remote animation overrode listening");
    set_state(ST_ARMED);advance(400);
    require(abs(area()-normal)<110,"stale animation replay");
    puts("Companion pose playback, expiry and voice preemption passed.");
    blink_now(); advance(16+64);
    require(area()<normal/5,"blink did not close");
    advance(150);
    require(area()>normal*9/10,"blink did not reopen");
    set_expr(EX_DEAD); advance(350);
    auto frozen=bakes();
    advance(6200);
    require(bakes()==frozen,"dead must stay still and never auto-blink");
    set_expr(EX_FOCUS); advance(350);
    const int focus=area();
    require(focus<normal*3/4,"focus lids not applied");
    set_expr(EX_SHAKE); advance(200);
    require(area()<focus*.8,"gesture did not override focus");
    set_expr(EX_LOVE); advance(300);
    require(area()<focus*.8,"explicit expression interrupted gesture");
    advance(1200);
    require(area()>focus*.8 && area()<normal*.8,"queued heart did not resume");
    set_paused(true);
    auto count=frames();
    advance(3000);
    require(frames()==count && lv_obj_has_flag(left,LV_OBJ_FLAG_HIDDEN),"paused rendering");
    set_state(ST_LISTEN);
    set_paused(false); advance(350);
    require(state()==ST_LISTEN,"voice wake was lost");
    int quiet=area();
    set_amplitude(1); advance(16);
    require(area()>quiet*1.08,"amplitude not reflected in listening pose");
    set_state(ST_THINK); advance(16+180+50);
    require(area()<normal/3,"thinking double blink 1");
    advance(175);
    require(area()<normal/3,"thinking double blink 2");
    set_state(ST_ARMED); advance(400);
    imu_sample(0,0,1,0,0,0);
    imu_sample(0,0,5,0,0,0);
    advance(270);
    imu_sample(0,0,1,0,0,0);
    advance(160);
    require(area()<900,"snap did not produce a vertical bar");
    advance(3930);
    require(area()<900,"snap ended before four seconds");
    advance(250);
    require(area()>3000,"snap did not release");
    
    auto wake=[]() { set_paused(true); set_paused(false); };
    auto center=[left]() {
        lv_obj_update_layout(lv_screen_active());
        return lv_obj_get_x(left)+raster::size/2;
    };
    auto tilt=[&](float x,float y,float z,int samples) {
        for (int n=0;n<samples;n++) {
            imu_sample(x,y,z,0,0,0);
            advance(33);
        }
    };
    for(int sign:{1,-1}){
        wake();
        tilt(0,0,1,2);
        for(int i=1;i<=4;++i) {
            float angle=i*.06f;
            imu_sample(sign*sinf(angle),0,cosf(angle),0,-sign*105,0);
            advance(33);
        }
        auto offset=[left](){
            lv_obj_update_layout(lv_screen_active());
            return lv_obj_get_y(left)+raster::size/2-328;
        };
        require(offset()*sign < -3,"vertical gyro kick followed pitch");
        tilt(.5f*sign,0,.8660254f,16);
        require(offset()*sign < -17 && abs(center()-158)<3,"vertical gaze did not compensate pitch");
    }
    wake();
    tilt(0,0,1,1);
    tilt(0,.5f,.8660254f,19);
    int target=center();
    require(target>=186,"no gaze lock while armed");
    tilt(0,.5f,.8660254f,14);
    require(abs(center()-target)<=3 && state()==ST_ARMED,"gaze drifted with stationary wrist");
    tilt(0,-.5f,.8660254f,20);
    require(center()<139,"gaze did not mirror");
    wake();
    tilt(0,.8660254f,.5f,58);
    require(abs(center()-158)<=3,"tilted wake must use the current pose as neutral");
    tilt(0,.8660254f,.5f,41);
    int glance1=center(), y1=lv_obj_get_y(left);
    require(hypotf(glance1-158,y1+raster::size/2-328)>7,"no glance by three seconds");
    tilt(0,.8660254f,.5f,10);
    require(abs(center()-glance1)<=3,"tilted wrist pulled gaze away from new fixation");
    tilt(0,.8660254f,.5f,82);
    int glance2=center();
    require(hypotf(glance2-glance1,lv_obj_get_y(left)-y1)>5,"second glance suppressed by IMU");
    wake();
    set_expr(EX_LOVE);
    advance(320);
    tilt(0,0,1,1);
    for (int i=0;i<64;i++) {
        float sign=(i/3)%2 ? -1.f : 1.f;
        imu_sample(2.4f*sign,0,1,320*sign,0,0);
        advance(33);
        if (i>14) require(area()<1500,"shake released during repeated movement");
    }
    tilt(0,0,1,29);
    require(area()<1500,"shake released before one second");
    advance(250);
    require(area()>1550 && area()<2700,"previous expression not restored after shake");
    puts("Tilt-relative glance cadence and sustained shake with one-second release passed.");
    wake();
    tilt(0,1,0,32);
    require(state()==ST_ARMED,"vertical wake immediately went to sleep");
    wake();
    auto span=[left](bool horizontal) {
        auto buf=static_cast<const uint32_t *>(lv_canvas_get_buf(left));
        int n=raster::size,lo=n,hi=0;
        for (int i=0;i<n*n;i++) if (buf[i]>>31) {
            int coord=horizontal ? i%n : i/n;
            lo=std::min(lo,coord); hi=std::max(hi,coord);
        }
        return hi-lo+1;
    };
    advance(220);
    int w=span(true),h=span(false);
    look_at(405,328);
    advance(64);
    require(span(true)>w+4 && span(false)<h-3,"missing jelly stretch");
    advance(520);
    require(abs(span(true)-w)<=2 && abs(span(false)-h)<=3,"stretch failed to settle");
    bool glanced=false;
    for (int i=0;i<130;i++) {
        advance(32);
        int y=lv_obj_get_y(left)+raster::size/2;
        if (abs(center()-158)>5 || abs(y-328)>5) glanced=true;
    }
    require(glanced && state()==ST_ARMED,"no spontaneous glance on the active dial");
    
    
    watchface::set_time(10,9,30);
    lv_refr_now(nullptr);
    static uint32_t before[W*H];
    memcpy(before,fb,sizeof(fb));
    for (int d=0;d<360;d++) {
        watchface::set_second_fraction(d/6.f);
        lv_refr_now(nullptr);
        int x=int(205+180*sinf(d*.01745329252f));
        int y=int(251-180*cosf(d*.01745329252f));
        const auto px=fb[y*W+x];
        require(((px>>16)&255)>200 && (px&255)<110,"second hand skipped angle");
    }
    watchface::set_second_fraction(30);
    lv_refr_now(nullptr);
    require(!memcmp(before,fb,sizeof(fb)),"second hand left trails");
    watchface::set_aod(true);
    lv_refr_now(nullptr);
    watchface::set_aod(false);
    lv_refr_now(nullptr);
    require(!memcmp(before,fb,sizeof(fb)),"hands missing on AOD exit");
    puts("IMU hold, mirror, glance, jelly, full 360-degree sweep and AOD restore passed.");

    std::string full;
    for (int i=0;i<42;i++) full+="表";
    auto plan=reply_ui::layout("[happy]"+full+"[love]继续");
    const auto &lines=plan.lines;
    require(lines.size()==4 && plan.cues.size()==2 && plan.cues.back().expression==EX_LOVE && plan.cues.back().offset==full.size(),"wrong page break or expression");
    for (int i=0;i<3;i++)
        require(lines[i].pixels==336 && lines[i].text.size()==42 && plan.cues[0].expression==EX_HAPPY,
                "expected 14 full-width glyphs per line");
    require(reply_ui::layout("收到啦！[happy]").cues[0].offset==12,"trailing tag ignored");
    auto mixed=reply_ui::layout("[happy]一二三四五六七八九十一二三四。\n电脑已连接 [USB] 12345678901234567890");
    std::string joined;
    for (auto &line:mixed.lines) {
        require(line.pixels<=336 && line.text.find("。")!=0,"punctuation or overflow");
        joined+=line.text;
    }
    require(joined.find("[USB]")!=std::string::npos && joined.find("[happy]")==std::string::npos,
            "unexpected tag removal");
    wake();
    auto *panel=watchface::answer_layer();
    auto inlineTags=reply_ui::layout("[happy]你好[love]呀[neutral]！");
    require(inlineTags.lines.size()==1 && inlineTags.lines[0].text=="你好呀！" &&
            inlineTags.cues.size()==3 && inlineTags.cues[1].offset==6 &&
            inlineTags.cues[2].offset==9,"inline tags took space or moved to a new row");
    reply_ui::receive(panel,"[hap",false,lv_tick_get());
    require(reply_ui::update(lv_tick_get()) && !lv_obj_get_child_count(panel),"partial tag leaked");
    reply_ui::receive(panel,"[happy]你好，今天过得怎么样？[lo",false,lv_tick_get());
    auto streamFor=[&](int ms) {
        for (int i=0;i<ms;i+=20) {
            lv_tick_inc(20);
            require(reply_ui::update(lv_tick_get()),"premature termination");
            tick();
        }
    };
    streamFor(250);
    reply_ui::receive(panel,"[happy]你好，今天过得怎么样？[love]真好！",true,lv_tick_get());
    streamFor(180);
    require(area()<1300,"future tag applied before its text");
    streamFor(520);
    auto *streamLabel=lv_obj_get_child(lv_obj_get_child(panel,0),0);
    require(area()>1550 && area()<2700 && !strcmp(lv_label_get_text(streamLabel),"你好，今天过得怎么样？真好！"),
            "split tag failed or subtitle reflowed");
    reply_ui::clear();
    set_state(ST_THINK);
    advance(450);
    reply_ui::start(panel,"[happy]"+full+"[love]继续",lv_tick_get());
    bool complete=false,sawSecond=false;
    for (int t=20;t<14000;t+=20) {
        lv_tick_inc(20);
        if (!reply_ui::update(lv_tick_get())) { complete=true; break; }
        tick();
        auto *card=lv_obj_get_child(panel,0);
        require(card && state()==ST_SPEAK && !lv_obj_has_flag(left,LV_OBJ_FLAG_HIDDEN),"eyes and captions must coexist");
        if (t%100==0) lv_refr_now(nullptr);
        if (t==4400) {
            require(area()<1150 && area()>400,"happy pose expired on long page");
            for (int n=0;n<3;n++) {
                auto *label=lv_obj_get_child(card,n);
                require(strlen(lv_label_get_text(label))==42,"full line truncated");
                int lit=0;
                for (int y=382+30*n;y<407+30*n;y++) for (int x=349;x<372;x++)
                    if ((fb[y*W+x]&255)>140) lit++;
                require(lit>30,"fourteenth glyph not painted");
            }
        }
        if (t==4780) {
            require(!strcmp(lv_label_get_text(lv_obj_get_child(card,0)),""),"page exceeded 3 s after final glyph");
        }
        if (t>5100 && area()>1200 && area()<2700) sawSecond=true;
    }
    require(complete && sawSecond && lv_obj_get_child_count(panel)==0,"reply page transition or cleanup failed");
    set_state(ST_ARMED);
    advance(480);
    require(area()>3000,"reply expression not released");
    puts("Subtitle widths, punctuation, tag filtering, long hold, page switch and reset passed.");
    puts("White dial: blink, freeze, gesture priority, resume, amplitude, double blink and snap passed.");
}


static void preview() {
    using namespace eyeui;
    watchface::set_time(10,9,30);
    watchface::set_battery(86);
    watchface::set_steps(6400);
    set_state(ST_ARMED);
    for (int t=0;t<540;t++) {
        switch (t) {
            case 24: blink_now(); break;
            case 55: set_expr(EX_CURIOUS); break;
            case 125: set_expr(EX_NEUTRAL); set_state(ST_LISTEN); break;
            case 230: set_state(ST_THINK); break;
            case 302: set_state(ST_SPEAK); set_expr(EX_HAPPY); break;
            case 355: set_expr(EX_EXCITED); break;
            case 415: set_expr(EX_LOVE); break;
            case 505: set_state(ST_ARMED); set_expr(EX_NEUTRAL); break;
        }
        if (t>=125 && t<230) set_amplitude((t%24<16 ? (t%8)*.11f : .02f));
        if (t>=302 && t<415 && t%6==0) typing_pulse();
        lv_tick_inc((t+1)*1000/60-t*1000/60);
        tick();
        lv_refr_now(nullptr);
        fwrite(fb,sizeof(fb),1,stdout);
    }
}


static void replay(bool reply,bool shake=false) {
    using namespace eyeui;
    set_state(ST_ARMED);
    watchface::set_battery(86);
    watchface::set_steps(6400);
    const char *message="[happy]今天已经走了六千四百步，[curious]离目标还差一千六百步。晚饭后再散步二十分钟吧。"
                        "[love]我会陪你一起走。";
    float yaw=0,pitch=0;
    bool speaking=false;
    for (int t=0;t<(reply ? 600 : shake ? 300 : 540);t++) {
        lv_tick_inc((t+1)*1000/60-t*1000/60);
        float sec=30+t/60.f;
        if (t%60==0) watchface::set_time(10,9,sec);
        else if (!(t%2)) watchface::set_second_fraction(sec);
        if (shake) {
            if (!(t%2)) {
                const float force=(t>=50 && t<=160) ? ((t/6)%2 ? -1.f : 1.f) : 0.f;
                imu_sample(force*2.4f,0,1,force*320,0,0);
            }
        } else if (reply) {
            if (t==12) set_state(ST_THINK);
            if (t==54) {
                reply_ui::start(watchface::answer_layer(),message,lv_tick_get());
                speaking=true;
            }
            if (speaking && !reply_ui::update(lv_tick_get())) {
                speaking=false;
                set_state(ST_ARMED);
                set_expr(EX_NEUTRAL);
            }
        } else if (!(t%2)) {
            auto step=[t](int at,int length) {
                float k=std::clamp((t-at)/float(length),0.f,1.f);
                return k*k*(3-2*k);
            };
            float x=32*(step(25,18)-2*step(95,22)+step(168,22));
            float y=23*(-step(165,20)+2*step(213,18)-step(255,18));
            float r=x*.01745329252f,p=y*.01745329252f;
            imu_sample(sinf(p),sinf(r)*cosf(p),cosf(p)*cosf(r),30*(x-yaw),30*(y-pitch),0);
            yaw=x;
            pitch=y;
            if (t>=300 && t<338) look_at(t<318 ? 405 : 5,328);
        }
        tick();
        lv_refr_now(nullptr);
        fwrite(fb,sizeof(fb),1,stdout);
    }
}

int main(int argc,char **argv) {
    lv_init();
    auto *display=lv_display_create(W,H);
    const bool rgb565=getenv("RGB565")!=nullptr;
    lv_display_set_color_format(display,rgb565 ? LV_COLOR_FORMAT_RGB565 : LV_COLOR_FORMAT_ARGB8888);
    lv_display_set_flush_cb(display,flush);
    lv_display_set_buffers(display,drawbuf,nullptr,rgb565 ? W*20*2 : sizeof(drawbuf),LV_DISPLAY_RENDER_MODE_PARTIAL);
    watchface::init();
    eyeui::init();
    watchface::init_foreground();
    if (argc==2 && !strcmp(argv[1],"--shake")) { replay(false,true); return 0; }
    if (argc==2 && !strcmp(argv[1],"--gaze")) { replay(false); return 0; }
    if (argc==2 && !strcmp(argv[1],"--reply")) { replay(true); return 0; }
    if (argc==2 && !strcmp(argv[1],"--preview")) { preview(); return 0; }
    if (argc==2 && !strcmp(argv[1],"--test")) { integration_test(); return 0; }
    eyeui::set_state(eyeui::ST_ARMED);
    if (getenv("EYE")) eyeui::set_expr(eyeui::expression_named(getenv("EYE")));
    for (int n=0;n<40;n++) { lv_tick_inc(16); eyeui::tick(); }
    watchface::set_time(10,9,30);
    watchface::set_battery(86);
    watchface::set_steps(6400);
    if (const char *text=getenv("REPLY")) {
        reply_ui::start(watchface::answer_layer(),text,lv_tick_get());
        for (int t=0;t<110;t++) {
            lv_tick_inc(20);
            if (!reply_ui::update(lv_tick_get())) break;
            eyeui::tick();
        }
    }
    if (getenv("AOD")) { eyeui::set_paused(true); watchface::set_aod(true); }
    lv_refr_now(nullptr);
    FILE *f=fopen(getenv("OUTPUT") ? getenv("OUTPUT") : "/tmp/white.ppm","wb");
    if (!f) return 1;
    fprintf(f,"P6\n%d %d\n255\n",W,H);
    for (uint32_t v:fb) {
        fputc((v>>16)&255,f); fputc((v>>8)&255,f); fputc(v&255,f);
    }
    fclose(f);
}
