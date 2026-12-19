#include "watch_face.h"
#include "dial_hands.h"
#include <algorithm>
#include <cstring>

#include <cmath>
#include <cstdio>

#include "lvgl.h"
#include "esp_heap_caps.h"

extern "C" {
extern const lv_font_t dial_font_44;
}

namespace watchface {
namespace {

constexpr int W = 410;
constexpr int H = 502;
constexpr int CX = W / 2;
constexpr int CY = H / 2;

const uint32_t CREAM = 0xF8F2E6;
const uint32_t NAVY  = 0x1F2A44;

lv_obj_t *s_aod_dial=nullptr, *s_aod_time=nullptr, *s_info=nullptr;
lv_obj_t *s_fg_img=nullptr, *s_answer_layer=nullptr;
lv_image_dsc_t s_corner_dsc[4]={};
bool s_aod_on=false;
int battery=-1, steps=0;
int lastHour=0,lastMinute=0;
float lastSecond=0;




constexpr int cornerRadius=88;


constexpr float markInset=15.f, safeCorner=104.f;
void minute_mark(uint8_t *mask,int i) {
  const float angle=i*.10471975512f;
  const float ux=sinf(angle),uy=-cosf(angle);
  const bool major=i%5==0;
  const float radius=major ? 4.f : 3.5f;
  const float shaft=(major ? 21.f : 15.f)-2*radius;
  const float corner=safeCorner-markInset-radius;
  float lo=0,hi=330;
  for (int j=0;j<16;j++) {
    float r=(lo+hi)*.5f;
    float x=std::max(0.f,r*fabsf(ux)-(CX-safeCorner));
    float y=std::max(0.f,r*fabsf(uy)-(CY-safeCorner));
    if (x*x+y*y<corner*corner) lo=r;
    else hi=r;
  }
  float cx=CX+ux*(lo-shaft*.5f),cy=CY+uy*(lo-shaft*.5f);
  
  for (int y=std::max(0,int(cy)-13);y<std::min(H,int(cy)+14);y++) {
    for (int x=std::max(0,int(cx)-13);x<std::min(W,int(cx)+14);x++) {
      float dx=x+.5f-cx,dy=y+.5f-cy;
      float t=std::clamp(dx*ux+dy*uy,-shaft*.5f,shaft*.5f);
      dx-=ux*t;
      dy-=uy*t;
      float dist=sqrtf(dx*dx+dy*dy);
      float a=std::clamp((radius-dist)*.76f+.5f,0.f,1.f);
      float light=(dx*.48f+dy*.88f)/radius;
      float value=(major ? 180.f : 65.f)+light*(major ? 16.f : 9.f);
      auto &pixel=mask[y*W+x];
      pixel=uint8_t(pixel+(value-pixel)*a+.5f);
    }
  }
}



void stroke(uint8_t *mask,float cx,float cy,float ux,float uy,float len,float width,int opacity) {
  const float half=(len-width)*.5f;
  const int r=int(ceilf(len*.5f+1));
  for (int y=std::max(0,int(cy)-r);y<std::min(H,int(cy)+r+1);y++) {
    for (int x=std::max(0,int(cx)-r);x<std::min(W,int(cx)+r+1);x++) {
      float dx=x+.5f-cx,dy=y+.5f-cy;
      float projection=std::clamp(dx*ux+dy*uy,-half,half);
      dx-=projection*ux;
      dy-=projection*uy;
      float a=std::clamp(width*.5f+.5f-sqrtf(dx*dx+dy*dy),0.f,1.f);
      auto &pixel=mask[y*W+x];
      pixel=std::max(pixel,uint8_t(a*opacity+.5f));
    }
  }
}

void numeral(uint8_t *mask,char letter,int cx,int cy) {
  lv_font_glyph_dsc_t glyph{};
  if (!lv_font_get_glyph_dsc(&dial_font_44,&glyph,letter,0)) return;
  auto *buf=lv_draw_buf_create(glyph.box_w,glyph.box_h,LV_COLOR_FORMAT_A8,0);
  if (!buf) return;
  if (lv_font_get_glyph_bitmap(&glyph,buf)) {
    auto alpha=[&](int x,int y)->float {
      if (x<0 || y<0 || x>=glyph.box_w || y>=glyph.box_h) return 0;
      return buf->data[y*buf->header.stride+x];
    };
    constexpr float scale=1.38f;
    for (int y=-26;y<26;y++) for (int x=-24;x<24;x++) {
      float u=(x+.5f)/scale+(glyph.box_w-1)*.5f;
      float v=(y+.5f)/scale+(glyph.box_h-1)*.5f;
      int i=int(floorf(u)), j=int(floorf(v));
      u-=i; v-=j;
      float a=alpha(i,j)*(1-u)+alpha(i+1,j)*u;
      float b=alpha(i,j+1)*(1-u)+alpha(i+1,j+1)*u;
      auto &pixel=mask[(cy+y)*W+cx+x];
      float coverage=std::clamp((a*(1-v)+b*v-127.5f)*1.38f+127.5f,0.f,255.f);
      pixel=std::max(pixel,uint8_t(coverage+.5f));
    }
  }
  lv_font_glyph_release_draw_data(&glyph);
  lv_draw_buf_destroy(buf);
}

void make_indexes(lv_obj_t *scr) {
  auto *mask=static_cast<uint8_t*>(heap_caps_aligned_alloc(64,W*H,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
  if (!mask) { printf("[dial] index allocation failed\n"); return; }
  
  
  uint32_t seed=3821;
  for (int y=0;y<H;y++) for (int x=0;x<W;x++) {
    const float dx=fabsf(x+.5f-CX)-(CX-cornerRadius),dy=fabsf(y+.5f-CY)-(CY-cornerRadius);
    const float u=std::max(0.f,dx),v=std::max(0.f,dy);
    float edge=cornerRadius-std::min(0.f,std::max(dx,dy))-sqrtf(u*u+v*v);
    if (edge<=0) { mask[y*W+x]=0; continue; }
    float bevel=std::max(0.f,1-edge/13);
    float a=(x-145.f)/W,b=(y-135.f)/H;
    seed=1664525u*seed+1013904223u;
    float grain=float(seed>>28)*.52f;
    mask[y*W+x]=uint8_t(std::min(255.f,1+grain+10*(a*a+b*b)+30*bevel*bevel));
  }
  for (int i=0;i<60;i++) minute_mark(mask,i);
  
  for (int y=50;y<116;y++) for (int x=CX-30;x<CX+30;x++) {
    float u=fabsf(x+.5f-CX), v=y+.5f-60;
    float t=std::clamp(((20-u)*20+v*46)/(20*20+46*46),0.f,1.f);
    float dx=u-20*(1-t),dy=v-46*t;
    float side=sqrtf(dx*dx+dy*dy);
    float d=(v<0 && u<=20) ? -v : (u*46+v*20<=920 && v>=0 ? 0.f : side);
    mask[y*W+x]=std::max(mask[y*W+x],uint8_t(255*std::clamp(6.f-d,0.f,1.f)));
  }
  stroke(mask,74,CY,1,0,49,15,255);
  stroke(mask,W-74,CY,1,0,49,15,255);
  stroke(mask,CX,440,1,0,49,15,255);
  numeral(mask,'X',92,74);  numeral(mask,'I',117,74);
  numeral(mask,'I',311,74);
  numeral(mask,'X',58,159);
  numeral(mask,'I',344,159); numeral(mask,'I',361,159);
  numeral(mask,'8',58,343); numeral(mask,'4',352,343);
  numeral(mask,'7',102,426); numeral(mask,'5',308,426);
  s_fg_img=lv_canvas_create(scr);
  lv_obj_remove_style_all(s_fg_img);
  lv_canvas_set_buffer(s_fg_img,mask,W,H,LV_COLOR_FORMAT_A8);
  lv_obj_set_size(s_fg_img,W,H);
  lv_obj_clear_flag(s_fg_img,LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_image_recolor(s_fg_img,lv_color_hex(0x303346),0);
  lv_obj_set_style_image_recolor_opa(s_fg_img,LV_OPA_COVER,0);
}

void update_info() {
  if (!s_info) return;
  char text[48],power[12]="--";
  if (battery>=0) snprintf(power,sizeof(power),"%d%%",battery);
  snprintf(text,sizeof(text),"%s   " LV_SYMBOL_BULLET "   %d STEPS",power,steps);
  lv_label_set_text(s_info,text);
}
} 

void init() {
  lv_obj_t *scr = lv_screen_active();
  lv_obj_set_style_bg_color(scr, lv_color_hex(CREAM), 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

  
  
  s_aod_dial = lv_obj_create(scr);
  lv_obj_remove_style_all(s_aod_dial);
  lv_obj_set_size(s_aod_dial, W, H);
  lv_obj_set_pos(s_aod_dial, 0, 0);
  lv_obj_set_style_bg_color(s_aod_dial, lv_color_hex(0x000000), 0);
  lv_obj_set_style_bg_opa(s_aod_dial, LV_OPA_COVER, 0);
  lv_obj_clear_flag(s_aod_dial, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(s_aod_dial, LV_OBJ_FLAG_HIDDEN);

  const int R = cornerRadius;
  for (int c = 0; c < 4; ++c) {
    const uint32_t bytes = (uint32_t)R * R * 4;
    uint32_t *buf = (uint32_t *)heap_caps_aligned_alloc(
        64, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) continue;
    for (int y = 0; y < R; ++y) {
      for (int x = 0; x < R; ++x) {
        float lx = (float)x + 0.5f;
        float ly = (float)y + 0.5f;
        if (c == 1 || c == 3) lx = (float)R - lx;
        if (c == 2 || c == 3) ly = (float)R - ly;
        const float d = sqrtf((lx - R) * (lx - R) + (ly - R) * (ly - R)) - (float)R;
        float cov = d + 0.5f;
        if (cov < 0.0f) cov = 0.0f;
        if (cov > 1.0f) cov = 1.0f;
        const uint32_t a = (uint32_t)(cov * 255.0f + 0.5f);
        buf[y * R + x] = (a << 24);   
      }
    }
    s_corner_dsc[c].header.magic = LV_IMAGE_HEADER_MAGIC;
    s_corner_dsc[c].header.cf = LV_COLOR_FORMAT_ARGB8888;
    s_corner_dsc[c].header.w = R;
    s_corner_dsc[c].header.h = R;
    s_corner_dsc[c].header.stride = R * 4;
    s_corner_dsc[c].data_size = bytes;
    s_corner_dsc[c].data = (const uint8_t *)buf;

    lv_obj_t *img = lv_image_create(scr);
    lv_obj_remove_style_all(img);
    lv_image_set_src(img, &s_corner_dsc[c]);
    if (c == 0) lv_obj_set_pos(img, 0, 0);
    if (c == 1) lv_obj_set_pos(img, W - R, 0);
    if (c == 2) lv_obj_set_pos(img, 0, H - R);
    if (c == 3) lv_obj_set_pos(img, W - R, H - R);
    lv_obj_clear_flag(img, LV_OBJ_FLAG_CLICKABLE);
  }
}


void init_foreground() {
  auto *scr=lv_screen_active();
  lv_obj_set_style_bg_color(scr,lv_color_hex(CREAM),0);
  make_indexes(scr);
  s_aod_time=lv_label_create(scr);
  lv_obj_remove_style_all(s_aod_time);
  lv_obj_set_style_text_font(s_aod_time,&lv_font_montserrat_44,0);
  lv_obj_set_style_text_color(s_aod_time,lv_color_hex(0xE8E1D3),0);
  lv_obj_align(s_aod_time,LV_ALIGN_CENTER,0,36);
  lv_obj_add_flag(s_aod_time,LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(s_aod_time,LV_OBJ_FLAG_CLICKABLE);
  s_info=lv_label_create(scr);
  lv_obj_remove_style_all(s_info);
  lv_obj_set_style_text_font(s_info,&lv_font_montserrat_20,0);
  lv_obj_set_style_text_color(s_info,lv_color_hex(NAVY),0);
  lv_obj_set_style_text_align(s_info,LV_TEXT_ALIGN_CENTER,0);
  lv_obj_align(s_info,LV_ALIGN_CENTER,0,-94);
  lv_obj_clear_flag(s_info,LV_OBJ_FLAG_CLICKABLE);
  update_info();

  hands::init(scr,CX,CY);
  
  s_answer_layer = lv_obj_create(scr);
  lv_obj_remove_style_all(s_answer_layer);
  lv_obj_set_size(s_answer_layer, W, H);
  lv_obj_set_pos(s_answer_layer, 0, 0);
  lv_obj_set_style_bg_opa(s_answer_layer, LV_OPA_TRANSP, 0);
  lv_obj_clear_flag(s_answer_layer, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_clear_flag(s_answer_layer, LV_OBJ_FLAG_SCROLLABLE);
}

void set_aod(bool on) {
  if (on==s_aod_on) return;
  s_aod_on=on;
  if (s_fg_img) lv_obj_set_flag(s_fg_img,LV_OBJ_FLAG_HIDDEN,on);
  lv_obj_set_flag(s_aod_dial,LV_OBJ_FLAG_HIDDEN,!on);
  lv_obj_set_flag(s_aod_time,LV_OBJ_FLAG_HIDDEN,!on);
  lv_obj_set_style_text_color(s_info,lv_color_hex(on ? 0x8F8779 : NAVY),0);
  hands::visible(!on);
  if (!on) hands::set_time(lastHour,lastMinute,lastSecond);
  aod_shift(0,0);
}

void aod_shift(int dx,int dy) {
  for (auto *obj : {s_aod_time,s_info}) {
    if (!obj) continue;
    lv_obj_set_style_translate_x(obj,s_aod_on ? dx : 0,0);
    lv_obj_set_style_translate_y(obj,s_aod_on ? dy : 0,0);
  }
}

void set_battery(int pct) {
  if (battery==pct) return;
  battery=pct;
  update_info();
}
void set_steps(int count) {
  if (steps==count) return;
  steps=count;
  update_info();
}

void set_time(int hour,int minute,float second) {
  if (!s_aod_time) return;
  lastHour=hour;
  lastMinute=minute;
  lastSecond=second;
  char time[12];
  snprintf(time,sizeof(time),"%02d:%02d",hour,minute);
  if (strcmp(time,lv_label_get_text(s_aod_time))) lv_label_set_text(s_aod_time,time);
  hands::set_time(hour,minute,second);
}
void set_second_fraction(float sec) { hands::sweep(sec); }
lv_obj_t *answer_layer() { return s_answer_layer; }
void to_front() {}
} 
