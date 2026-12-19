#include "dial_hands.h"
#include "esp_heap_caps.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>

namespace watchface::hands {
namespace {
constexpr uint32_t ink=0x11121A, enamel=0xFFFDF6, red=0xEF3528;
constexpr float rad=.01745329252f;
constexpr int tail=30, tip=183;
int pivotX, pivotY;
bool hidden=false;
float readingMix=0;
struct Hand {
    int length;
    float radius;
    lv_obj_t *canvas=nullptr;
    uint32_t *pixels=nullptr;
    int width=0, height=0;
    float lastAngle=-1;
    int opacity=255;
};
Hand hour{86,7.65f}, minute{157,7.05f}, second{tip,1.35f};
lv_obj_t *pin=nullptr;

float unit(float v) { return std::clamp(v,0.f,1.f); }
float sq(float a) { return a*a; }
uint32_t mix(uint32_t a,uint32_t b,float weight) {
    const unsigned k=unsigned(256*unit(weight));
    const uint32_t rb=((a&0xff00ff)*(256-k)+(b&0xff00ff)*k)>>8;
    const uint32_t g=((a&0xff00)*(256-k)+(b&0xff00)*k)>>8;
    return (rb&0xff00ff)|(g&0xff00);
}



uint32_t paint(float d,float shadow,uint32_t color,float inner=0,uint32_t core=enamel) {
    float a=unit(.5f-d);
    float shade=.22f*sq(unit((6.f-shadow)/8.f))*(1-a);
    float opacity=a+shade;
    if (opacity<.002f) return 0;
    if (inner>0) color=mix(color,core,inner);
    if (shade>0) color=mix(ink,color,a/opacity);
    return (uint32_t(255*opacity+.5f)<<24)|color;
}

float capsule(float along,float across,float start,float end) {
    if (along<start) return sqrtf(sq(start-along)+sq(across));
    if (along>end) return sqrtf(sq(along-end)+sq(across));
    return fabsf(across);
}

lv_obj_t *layer(lv_obj_t *parent) {
    auto *canvas=lv_canvas_create(parent);
    lv_obj_remove_style_all(canvas);
    lv_obj_clear_flag(canvas,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(canvas,LV_OBJ_FLAG_SCROLLABLE);
    return canvas;
}



void contrast(Hand &hand,float dy) {
    if (!hand.canvas) return;
    float shade=unit((dy-.12f)/.30f)*readingMix;
    int opacity=int(255-(&hand==&second ? 237 : 207)*shade+.5f);
    if (hand.opacity==opacity) return;
    hand.opacity=opacity;
    lv_obj_set_style_image_opa(hand.canvas,opacity,0);
}

void draw(Hand &hand,float degrees) {
    if (!hand.canvas || hidden || degrees==hand.lastAngle) return;
    hand.lastAngle=degrees;
    const bool sweepHand=&hand==&second;
    const float start=sweepHand ? -tail : 0;
    const float dx=sinf(degrees*rad), dy=-cosf(degrees*rad);
    if (readingMix>0) contrast(hand,dy);
    const int pad=sweepHand ? 10 : 18;
    const int x0=int(floorf(std::min(start*dx,hand.length*dx)))-pad;
    const int y0=int(floorf(std::min(start*dy,hand.length*dy)))-pad;
    const int w=int(ceilf(std::max(start*dx,hand.length*dx)))+pad-x0;
    const int h=int(ceilf(std::max(start*dy,hand.length*dy)))+pad-y0;
    const float shadowU=dx*1.6f+dy*3.1f, shadowV=dx*3.1f-dy*1.6f;
    memset(hand.pixels,0,w*h*sizeof(uint32_t));
    for (int row=0;row<h;row++) {
        float y=y0+row+.5f;
        
        int first=0,last=w;
        if (fabsf(dy)>.15f) {
            float centre=y*dx/dy-x0, range=pad/fabsf(dy);
            first=std::max(0,int(floorf(centre-range)));
            last=std::min(w,int(ceilf(centre+range)));
        }
        float u=(x0+first+.5f)*dx+y*dy;
        float v=y*dx-(x0+first+.5f)*dy;
        for (int col=first;col<last;col++,u+=dx,v-=dy) {
            uint32_t value;
            if (sweepHand) {
                float d=capsule(u,v,start,tip)-hand.radius;
                float shadow=capsule(u-shadowU*.55f,v-shadowV*.55f,start,tip);
                value=paint(d,shadow,red);
            } else {
                float d=capsule(u,v,26,hand.length)-hand.radius;
                float stem=capsule(u,v,0,26)-1.9f;
                float shadow=capsule(u-shadowU,v-shadowV,26,hand.length)-hand.radius;
                const float facing=v*(.65f*dy-dx);
                uint32_t rim=mix(ink,0x525469,unit(-facing*.14f)*.62f);
                uint32_t core=mix(0xFFFFFE,0xDBD6CA,unit(.4f+.085f*facing)*.55f);
                value=paint(std::min(stem,d),shadow,rim,unit(-d-2.1f),core);
            }
            hand.pixels[row*w+col]=value;
        }
    }
    if (w!=hand.width || h!=hand.height) {
        lv_canvas_set_buffer(hand.canvas,hand.pixels,w,h,LV_COLOR_FORMAT_ARGB8888);
        lv_obj_set_size(hand.canvas,w,h);
        hand.width=w;
        hand.height=h;
    }
    lv_obj_set_pos(hand.canvas,pivotX+x0,pivotY+y0);
    lv_obj_invalidate(hand.canvas);
}
} 

void init(lv_obj_t *parent,int cx,int cy) {
    pivotX=cx;
    pivotY=cy;
    for (Hand *hand : {&hour,&minute,&second}) {
        
        int length=hand->length+(hand==&second ? tail : 0);
        int bound=int(ceilf(length*.707107f))+(hand==&second ? 22 : 38);
        hand->pixels=static_cast<uint32_t*>(heap_caps_aligned_alloc(
            64,bound*bound*4,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
        if (!hand->pixels) { printf("[dial] hand allocation failed\n"); continue; }
        hand->canvas=layer(parent);
    }
    alignas(32) static uint32_t cap[28*28];
    for (int y=0;y<28;y++) for (int x=0;x<28;x++) {
        float u=x-13.5f,v=y-13.5f;
        float d=sqrtf(u*u+v*v);
        float shadow=sqrtf(sq(u-1)+sq(v-2))-7;
        uint32_t capRed=mix(0xFF5D46,0xD91E19,.5f+.065f*(u+v));
        uint32_t color=mix(mix(ink,capRed,6.85f-d),enamel,3.2f-d);
        cap[y*28+x]=paint(d-7.9f,shadow,color);
    }
    pin=layer(parent);
    lv_canvas_set_buffer(pin,cap,28,28,LV_COLOR_FORMAT_ARGB8888);
    lv_obj_set_size(pin,28,28);
    lv_obj_set_pos(pin,cx-14,cy-14);
    set_time(0,0,0);
}

void reading(float amount) {
    if (amount==readingMix) return;
    readingMix=amount;
    for (Hand *hand : {&hour,&minute,&second})
        contrast(*hand,-cosf(hand->lastAngle*rad));
}

void visible(bool on) {
    hidden=!on;
    for (auto *obj : {hour.canvas,minute.canvas,second.canvas,pin}) {
        if (!obj) continue;
        if (on) lv_obj_clear_flag(obj,LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(obj,LV_OBJ_FLAG_HIDDEN);
    }
}

void set_time(int h,int m,float s) {
    const float minutes=m+s/60.f;
    draw(hour,(h%12)*30.f+minutes*.5f);
    draw(minute,minutes*6.f);
    sweep(s);
}
void sweep(float seconds) { draw(second,seconds*6.f); }
} 
