#include <initializer_list>
#include <cstdio>
#include "v52_face.h"
#include "eye_rig_v2.h"
#include "eye_v2_render.h"
#include "lvgl.h"
#include <math.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "v52_date_small.h"
#include "v52_icons_small.h"
#include "v52_digit_cells.h"
#include "v52_blink_frames.h"
#include "v52_percent.h"
#include "v52_batt_target.h"
#include "v52_bg_exact.h"
#include "v52_tick_pixels.h"
#include "v52_eye_sprites.h"
extern "C" const lv_font_t cjk24;
extern "C" const lv_font_t cjk18;
static lv_font_t s_sub_font;
extern "C" const lv_font_t cjk30;
extern "C" const lv_font_t aod_num96;
static lv_image_dsc_t v52_dsc(const uint32_t *data, int w, int h){ lv_image_dsc_t d={}; d.header.magic=LV_IMAGE_HEADER_MAGIC; d.header.cf=LV_COLOR_FORMAT_ARGB8888; d.header.w=w; d.header.h=h; d.header.stride=w*4; d.data=(const uint8_t*)data; d.data_size=(uint32_t)w*h*4; return d; }
static lv_image_dsc_t v52_dsc565(const uint16_t *data, int w, int h){ lv_image_dsc_t d={}; d.header.magic=LV_IMAGE_HEADER_MAGIC; d.header.cf=LV_COLOR_FORMAT_RGB565; d.header.w=w; d.header.h=h; d.header.stride=w*2; d.data=(const uint8_t*)data; d.data_size=(uint32_t)w*h*2; return d; }

namespace v52_face {
namespace {
constexpr int W=410,H=502,CX=205,CY=251;
lv_obj_t *s_layer,*s_time,*s_date,*s_eye,*s_card,*s_batt,*s_arc,*s_time_canvas,*s_eye_anim;
static lv_obj_t *s_batt_sym=nullptr;
static lv_obj_t *s_bg=nullptr,*s_aod_layer=nullptr,*s_aod_time=nullptr,*s_aod_date=nullptr,*s_aod_batt=nullptr,*s_aod_time_canvas=nullptr; static bool s_aod=false;
static lv_obj_t *s_circles[3]={}; static lv_obj_t *s_subtitle=nullptr,*s_subtitle2=nullptr,*s_sub_cover=nullptr,*s_status=nullptr; static lv_obj_t *s_wi=nullptr,*s_ai=nullptr;
static lv_obj_t *s_eye_b[2]={}; static lv_obj_t *s_eye_l[2]={}; static lv_image_dsc_t s_blink_dsc[13]; lv_obj_t *s_ticks[120]={}; static lv_obj_t *s_tick_canvas=nullptr; static uint32_t *s_tick_buf=nullptr;
uint32_t *s_buf;
bool s_paused=false;
static eye_rig_v2::Clip s_clip=eye_rig_v2::Clip::Neutral; static uint32_t s_clip_start=0; static uint32_t s_blink_next=0; static int s_expr_frame=-1; static uint32_t s_expr_until=0; static float s_look_tx=0.0f, s_look_ty=0.0f, s_look_x=0.0f, s_look_y=0.0f; static uint32_t s_look_until=0, s_idle_look_next=0;
uint32_t s_t0=0;
const uint32_t COPPER=0xC88A5E, DARK=0x000000, CARD=0x110C09;
void style_none(lv_obj_t* o){lv_obj_remove_style_all(o);lv_obj_clear_flag(o,LV_OBJ_FLAG_CLICKABLE); lv_obj_clear_flag(o,LV_OBJ_FLAG_SCROLLABLE);}
void tick_objs(){
  
  auto at=[&](float t,float &x,float &y){
    
    float x0=10,y0=10,x1=400,y1=492,r=62;
    float top=x1-x0-2*r, side=y1-y0-2*r, arc=1.5707963f*r;
    float per=2*top+2*side+4*arc;
    t=fmodf(t,per); if(t<0)t+=per;
    if(t<top){x=x0+r+t;y=y0;return;} t-=top;
    if(t<arc){float a=-1.5707963f+t/r;x=x1-r+cosf(a)*r;y=y0+r+sinf(a)*r;return;} t-=arc;
    if(t<side){x=x1;y=y0+r+t;return;} t-=side;
    if(t<arc){float a=t/r;x=x1-r+cosf(a)*r;y=y1-r+sinf(a)*r;return;} t-=arc;
    if(t<top){x=x1-r-t;y=y1;return;} t-=top;
    if(t<arc){float a=1.5707963f+t/r;x=x0+r+cosf(a)*r;y=y1-r+sinf(a)*r;return;} t-=arc;
    if(t<side){x=x0;y=y1-r-t;return;} t-=side;
    float a=3.1415926f+t/r;x=x0+r+cosf(a)*r;y=y0+r+sinf(a)*r;
  };
  float per=2*(400-10-124)+2*(492-10-124)+4*1.5707963f*62;
  for(int i=0;i<120;i++){
    float x,y; at(per*i/120.0f,x,y);
    float ux=CX-x,uy=CY-y; float m=sqrtf(ux*ux+uy*uy); if(m<1)m=1;
    float len=(i%10==0)?14:((i%5==0)?11:8);
    lv_obj_t* t=lv_obj_create(s_layer); style_none(t); s_ticks[i]=t;
    lv_obj_set_size(t,(i%10==0)?3:2,(int)len);
    lv_obj_set_style_radius(t,2,0);
    lv_obj_set_style_bg_color(t,lv_color_hex((i<60)?COPPER:0x3A261A),0);
    lv_obj_set_style_bg_opa(t,LV_OPA_COVER,0);
    lv_obj_set_pos(t,(int)(x-1),(int)(y-len/2));
    lv_obj_set_style_transform_pivot_x(t,1,0); lv_obj_set_style_transform_pivot_y(t,(int)len/2,0);
    lv_obj_set_style_transform_angle(t,(int)((-atan2f(ux,-uy))*180/3.14159f*10),0);
  }
}
}
void init(){
  s_layer=lv_obj_create(lv_screen_active()); style_none(s_layer);
  lv_obj_set_size(s_layer,W,H); lv_obj_set_pos(s_layer,0,0);
  lv_obj_set_style_bg_color(s_layer,lv_color_hex(DARK),0); lv_obj_set_style_bg_opa(s_layer,LV_OPA_COVER,0);
  static lv_image_dsc_t bg_dsc = v52_dsc565(v52_bg_rgb565,v52_bg_w,v52_bg_h);
  s_bg=lv_image_create(s_layer); style_none(s_bg); lv_image_set_src(s_bg,&bg_dsc); lv_obj_set_pos(s_bg,0,0);
  s_tick_canvas=lv_canvas_create(s_layer); style_none(s_tick_canvas); s_tick_buf=(uint32_t*)heap_caps_malloc(410*502*4,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT); lv_canvas_set_buffer(s_tick_canvas,s_tick_buf,410,502,LV_COLOR_FORMAT_ARGB8888); lv_obj_set_pos(s_tick_canvas,0,0);
  s_time_canvas=lv_canvas_create(s_layer); style_none(s_time_canvas);
  uint32_t *tb=(uint32_t*)heap_caps_malloc(313*78*4,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
  lv_canvas_set_buffer(s_time_canvas,tb,313,78,LV_COLOR_FORMAT_ARGB8888); lv_obj_align(s_time_canvas,LV_ALIGN_TOP_MID,0,92);
  s_eye_anim=lv_canvas_create(s_layer); style_none(s_eye_anim);
  uint32_t *eb=(uint32_t*)heap_caps_malloc(313*110*4,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
  lv_canvas_set_buffer(s_eye_anim,eb,313,110,LV_COLOR_FORMAT_ARGB8888); lv_obj_set_pos(s_eye_anim,48,210); lv_obj_add_flag(s_eye_anim,LV_OBJ_FLAG_HIDDEN);
  static lv_image_dsc_t ebody = v52_dsc((const uint32_t*)v52_eye_body,v52_eye_body_w,v52_eye_body_h);
  static lv_image_dsc_t elid = v52_dsc((const uint32_t*)v52_eye_lid,v52_eye_lid_w,v52_eye_lid_h);
  for(int i=0;i<2;i++){ s_eye_b[i]=lv_image_create(s_layer); style_none(s_eye_b[i]); lv_image_set_src(s_eye_b[i],&ebody); lv_image_set_pivot(s_eye_b[i],32,0); lv_obj_set_pos(s_eye_b[i],0,0); s_eye_l[i]=lv_image_create(s_layer); style_none(s_eye_l[i]); lv_image_set_src(s_eye_l[i],&elid); lv_image_set_pivot(s_eye_l[i],60,4); lv_obj_set_pos(s_eye_l[i],0,0); }
  s_sub_cover=lv_obj_create(s_layer); style_none(s_sub_cover); lv_obj_set_size(s_sub_cover,344,110); lv_obj_set_pos(s_sub_cover,33,348); lv_obj_set_style_bg_color(s_sub_cover,lv_color_hex(DARK),0); lv_obj_set_style_bg_opa(s_sub_cover,LV_OPA_COVER,0); lv_obj_add_flag(s_sub_cover,LV_OBJ_FLAG_HIDDEN);
  s_status=lv_label_create(s_layer); style_none(s_status);
  lv_obj_set_size(s_status,338,22); lv_obj_set_pos(s_status,36,366);
  lv_obj_set_style_text_font(s_status,&lv_font_montserrat_14,0); lv_obj_set_style_text_color(s_status,lv_color_hex(0xB87957),0); lv_obj_set_style_text_letter_space(s_status,1,0);
  lv_obj_set_style_text_align(s_status,LV_TEXT_ALIGN_CENTER,0); lv_obj_add_flag(s_status,LV_OBJ_FLAG_HIDDEN);
  memcpy(&s_sub_font, &cjk18, sizeof(lv_font_t)); s_sub_font.fallback=&cjk24;
  s_subtitle=lv_label_create(s_layer); style_none(s_subtitle);
  lv_obj_set_size(s_subtitle,338,92); lv_obj_set_pos(s_subtitle,36,390);
  lv_obj_set_style_text_font(s_subtitle,&s_sub_font,0); lv_obj_set_style_text_color(s_subtitle,lv_color_hex(0xE8E0D8),0);
  lv_obj_set_style_text_align(s_subtitle,LV_TEXT_ALIGN_CENTER,0); lv_obj_set_style_text_line_space(s_subtitle,6,0); lv_label_set_long_mode(s_subtitle,LV_LABEL_LONG_WRAP); lv_obj_add_flag(s_subtitle,LV_OBJ_FLAG_HIDDEN);
  { static const int xs[3]={116,187,258}; static const char* ic[3]={LV_SYMBOL_AUDIO,LV_SYMBOL_ENVELOPE,LV_SYMBOL_LIST};
    for(int i=0;i<3;i++){ lv_obj_t* b=lv_obj_create(s_layer); style_none(b); lv_obj_set_size(b,44,44); lv_obj_set_pos(b,xs[i],424); lv_obj_set_style_radius(b,LV_RADIUS_CIRCLE,0); lv_obj_set_style_bg_color(b,lv_color_hex(0x17110D),0); lv_obj_set_style_bg_opa(b,LV_OPA_COVER,0); lv_obj_set_style_border_color(b,lv_color_hex(0x7D573B),0); lv_obj_set_style_border_width(b,2,0); lv_obj_clear_flag(b,LV_OBJ_FLAG_SCROLLABLE); lv_obj_t* l=lv_label_create(b); style_none(l); lv_label_set_text(l,ic[i]); lv_obj_set_style_text_color(l,lv_color_hex(0xD8A176),0); lv_obj_center(l); s_circles[i]=b; } }
  s_aod_layer=lv_obj_create(s_layer); style_none(s_aod_layer); lv_obj_set_size(s_aod_layer,W,H); lv_obj_set_pos(s_aod_layer,0,0);
  lv_obj_set_style_bg_color(s_aod_layer,lv_color_hex(0x000000),0); lv_obj_set_style_bg_opa(s_aod_layer,LV_OPA_COVER,0);
  s_aod_time=lv_label_create(s_aod_layer); style_none(s_aod_time); lv_obj_set_width(s_aod_time,W); lv_obj_set_pos(s_aod_time,0,150);
  lv_obj_set_style_text_font(s_aod_time,&aod_num96,0); lv_obj_add_flag(s_aod_time,LV_OBJ_FLAG_HIDDEN); lv_obj_set_style_text_color(s_aod_time,lv_color_hex(0x9A6844),0); lv_obj_set_style_text_align(s_aod_time,LV_TEXT_ALIGN_CENTER,0); lv_label_set_text(s_aod_time,"07:00");
  s_aod_time_canvas=lv_canvas_create(s_aod_layer); style_none(s_aod_time_canvas);
  uint32_t *ab=(uint32_t*)heap_caps_malloc(313*78*4,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT); lv_canvas_set_buffer(s_aod_time_canvas,ab,313,78,LV_COLOR_FORMAT_ARGB8888); lv_obj_align(s_aod_time_canvas,LV_ALIGN_TOP_MID,0,180);
  s_aod_date=lv_label_create(s_aod_layer); style_none(s_aod_date); lv_obj_set_width(s_aod_date,W); lv_obj_set_pos(s_aod_date,0,134);
  lv_obj_set_style_text_font(s_aod_date,&cjk24,0); lv_obj_set_style_text_color(s_aod_date,lv_color_hex(0x876039),0); lv_obj_set_style_text_align(s_aod_date,LV_TEXT_ALIGN_CENTER,0); lv_label_set_text(s_aod_date,"4月1日周三");
  s_aod_batt=lv_label_create(s_aod_layer); style_none(s_aod_batt); lv_obj_set_width(s_aod_batt,W); lv_obj_set_pos(s_aod_batt,0,270);
  lv_obj_set_style_text_font(s_aod_batt,&lv_font_montserrat_22,0); lv_obj_set_style_text_color(s_aod_batt,lv_color_hex(0x876039),0); lv_obj_set_style_text_align(s_aod_batt,LV_TEXT_ALIGN_CENTER,0); lv_label_set_text(s_aod_batt,"86%");
  lv_obj_add_flag(s_aod_layer,LV_OBJ_FLAG_HIDDEN);
  s_t0=lv_tick_get();
}
void set_aod(bool on){ if(on==s_aod) return; s_aod=on;
  lv_obj_t *normal[]={s_bg,s_tick_canvas,s_time_canvas,s_eye_anim,s_eye_b[0],s_eye_b[1],s_eye_l[0],s_eye_l[1],s_sub_cover,s_status,s_subtitle,s_circles[0],s_circles[1],s_circles[2]};
  for(auto *o:normal) if(o){ if(on) lv_obj_add_flag(o,LV_OBJ_FLAG_HIDDEN); else lv_obj_clear_flag(o,LV_OBJ_FLAG_HIDDEN); }
  if(on) lv_obj_clear_flag(s_aod_layer,LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(s_aod_layer,LV_OBJ_FLAG_HIDDEN);
}
void look_at(int x, int y){
  int dx=x-205, dy=y-251;
  if(abs(dx)<30 && abs(dy)<30){ s_look_tx=0; s_look_ty=0; }
  else { s_look_tx=(float)dx/7.0f; s_look_ty=(float)dy/7.0f; if(s_look_tx>22)s_look_tx=22; if(s_look_tx<-22)s_look_tx=-22; if(s_look_ty>16)s_look_ty=16; if(s_look_ty<-16)s_look_ty=-16; }
  s_look_until=(uint32_t)lv_tick_get()+450;
}
void look_at_imu(float roll, float pitch){
  if (fabsf(roll) < 12.0f && fabsf(pitch) < 12.0f) { s_look_tx=0; s_look_ty=0; }
  else { s_look_tx=roll*0.35f; s_look_ty=pitch*0.30f; if(s_look_tx>22)s_look_tx=22; if(s_look_tx<-22)s_look_tx=-22; if(s_look_ty>16)s_look_ty=16; if(s_look_ty<-16)s_look_ty=-16; }
  s_look_until=(uint32_t)lv_tick_get()+180;
}
void set_expression(const char *text){
  if(!text) return;
  struct Tag { const char *tag; eye_rig_v2::Clip clip; };
  static const Tag tags[] = {
    {"[happy]",eye_rig_v2::Clip::Happy},{"[love]",eye_rig_v2::Clip::Love},{"[sad]",eye_rig_v2::Clip::Sad},
    {"[angry]",eye_rig_v2::Clip::Angry},{"[surprised]",eye_rig_v2::Clip::Surprised},{"[excited]",eye_rig_v2::Clip::Excited},
    {"[wink]",eye_rig_v2::Clip::Wink},{"[dead]",eye_rig_v2::Clip::Dead},{"[sleepy]",eye_rig_v2::Clip::Sleepy},
    {"[bored]",eye_rig_v2::Clip::Bored},{"[curious]",eye_rig_v2::Clip::Curious},{"[suspicious]",eye_rig_v2::Clip::Suspicious},
    {"[dizzy]",eye_rig_v2::Clip::Dizzy},{"[confused]",eye_rig_v2::Clip::Confused},{"[thinking]",eye_rig_v2::Clip::Thinking},
    {"[listening]",eye_rig_v2::Clip::Listening},{"[speaking]",eye_rig_v2::Clip::Speaking},{"[scared]",eye_rig_v2::Clip::Scared},{"[squint]",eye_rig_v2::Clip::Squint},
  };
  for (const Tag &t : tags) if (strstr(text, t.tag)) { s_clip=t.clip; s_clip_start=(uint32_t)lv_tick_get(); return; }
}
static void update_sprite_eyes(const eye_rig_v2::PairPose &pose){
  if(!s_eye_b[0]) return;
  static lv_image_dsc_t body_dsc = v52_dsc((const uint32_t*)v52_eye_body,v52_eye_body_w,v52_eye_body_h);
  static lv_image_dsc_t lid_dsc = v52_dsc((const uint32_t*)v52_eye_lid,v52_eye_lid_w,v52_eye_lid_h);
  static lv_image_dsc_t lidc_dsc = v52_dsc((const uint32_t*)v52_eye_lid_curve,v52_eye_lid_curve_w,v52_eye_lid_curve_h);
  const float baseCx[2]={150.5f-62.5f,150.5f+62.5f};
  const float lidShift[2]={-11.0f,11.0f};
  for(int i=0;i<2;i++){
    const eye_rig_v2::Pose &e=i?pose.right:pose.left;
    const float cx=baseCx[i]+pose.pairX+e.lookX, cy=59.5f+pose.pairY+e.lookY;
    lv_obj_t *b=s_eye_b[i], *l=s_eye_l[i];
    if(e.lidY>=30.0f) lv_obj_add_flag(b,LV_OBJ_FLAG_HIDDEN); else lv_obj_clear_flag(b,LV_OBJ_FLAG_HIDDEN);
    lv_image_set_scale_x(b,256); lv_image_set_scale_y(b,(uint32_t)(e.openness*256.0f));
    lv_obj_set_pos(b,(int)(48+cx-32.5f),(int)(210+cy-27.5f));
    const bool curved=e.lidCurve>2.0f;
    lv_image_set_src(l,curved?&lidc_dsc:&lid_dsc);
    lv_image_set_pivot(l,60,curved?8:4);
    lv_obj_set_pos(l,(int)(48+cx+lidShift[i]-60.5f),(int)(210+cy-34.5f+e.lidY-(curved?8:4)));
    lv_image_set_rotation(l,(int32_t)(e.lidAngle*10.0f));
  }
}
static void lerp_pose(const eye_rig_v2::Pose &a, const eye_rig_v2::Pose &b, float k, eye_rig_v2::Pose &o) {
  const float *pa = (const float*)&a, *pb = (const float*)&b; float *po = (float*)&o;
  for (size_t i = 0; i < sizeof(eye_rig_v2::Pose) / sizeof(float); ++i) po[i] = pa[i] + (pb[i] - pa[i]) * k;
}
static void lerp_pair(const eye_rig_v2::PairPose &a, const eye_rig_v2::PairPose &b, float k, eye_rig_v2::PairPose &o) {
  lerp_pose(a.left, b.left, k, o.left); lerp_pose(a.right, b.right, k, o.right);
  o.pairX = a.pairX + (b.pairX - a.pairX) * k; o.pairY = a.pairY + (b.pairY - a.pairY) * k;
  o.pairScale = a.pairScale + (b.pairScale - a.pairScale) * k; o.pairRot = a.pairRot + (b.pairRot - a.pairRot) * k;
  o.eyeGap = a.eyeGap + (b.eyeGap - a.eyeGap) * k;
}
static eye_rig_v2::PairPose s_last_pose; static bool s_have_last=false; static eye_rig_v2::PairPose s_trans_from; static uint32_t s_trans_start=0; static int s_last_clip_id=-1;
void tick(uint32_t ms){
  if(!s_eye_anim) return;
  if(s_blink_next==0) s_blink_next=ms+2800u+(uint32_t)(rand()%3500);
  if(s_clip==eye_rig_v2::Clip::Neutral && (int32_t)(ms-s_blink_next)>=0){
    s_clip=(rand()%5==0)?eye_rig_v2::Clip::DoubleBlink:eye_rig_v2::Clip::Blink;
    s_clip_start=ms; s_blink_next=ms+3200u+(uint32_t)(rand()%4500);
  }
  eye_rig_v2::PairPose pose;
  if(s_clip!=eye_rig_v2::Clip::Neutral){
    float t=(float)(ms-s_clip_start)/(float)eye_rig_v2::duration_ms(s_clip);
    if(t>=1.0f){ s_clip=eye_rig_v2::Clip::Neutral; s_blink_next=ms+2500u+(uint32_t)(rand()%3000); pose=eye_rig_v2::neutral(); }
    else pose=eye_rig_v2::evaluate(s_clip,t,ms/1000.0f);
  } else pose=eye_rig_v2::neutral();
  if(s_idle_look_next==0) s_idle_look_next=ms+2500u+(uint32_t)(rand()%5000);
  if((int32_t)(ms-s_look_until)>=0 && (int32_t)(ms-s_idle_look_next)>=0){
    int dir=rand()%4; float mag=9.0f+(float)(rand()%8);
    s_look_tx=(dir==0)?-mag:(dir==1)?mag:((float)(rand()%7)-3.0f);
    s_look_ty=(dir==2)?-mag*0.7f:(dir==3)?mag*0.7f:((float)(rand()%7)-3.0f);
    s_look_until=ms+600u+(uint32_t)(rand()%350);
    s_idle_look_next=ms+5000u+(uint32_t)(rand()%7000);
  }
  if((int32_t)(ms-s_look_until)>=0){ s_look_tx=0; s_look_ty=0; }
  s_look_x += (s_look_tx-s_look_x)*0.16f;
  s_look_y += (s_look_ty-s_look_y)*0.16f;
  pose.left.lookX += s_look_x*0.8f; pose.right.lookX += s_look_x*0.8f;
  pose.left.lookY += s_look_y*0.8f; pose.right.lookY += s_look_y*0.8f;
  pose.left.persp += s_look_x*0.025f; pose.right.persp += s_look_x*0.025f;
  if(s_last_clip_id != (int)s_clip){
    if(s_have_last) s_trans_from = s_last_pose; else s_trans_from = pose;
    s_trans_start = ms; s_last_clip_id = (int)s_clip;
  }
  float bt = (float)(ms - s_trans_start) / 160.0f;
  if(bt < 1.0f){ if(bt < 0) bt = 0; float k = bt*bt*(3.0f-2.0f*bt); lerp_pair(s_trans_from, pose, k, pose); }
  s_last_pose = pose; s_have_last = true;
  update_sprite_eyes(pose);
}
void set_time(const char *hhmm){
  if(!hhmm || !s_time_canvas) return;
  uint32_t *buf=(uint32_t*)lv_canvas_get_buf(s_time_canvas);
  if(!buf) return;
  memset(buf,0,313*78*4);
  if(s_aod_time) lv_label_set_text(s_aod_time,hhmm);
  char out[5]={'0','0',':','0','0'};
  for(int i=0;i<5 && hhmm[i];i++) out[i]=hhmm[i];
  int idx[5]; int total=0;
  for(int i=0;i<5;i++){ char c=out[i]; int k=10; if(c>='0'&&c<='9') k=c-'0'; idx[i]=k; total+=(i==2?8:v52_glyphs[k].w) + (i==2?2:2); }
  int x=(313-total)/2;
  for(int i=0;i<5;i++){
    const V52Glyph &g=v52_glyphs[idx[i]];
    if(idx[i]==10){
      for(int cy : {25,53}) for(int yy=-6;yy<=6;yy++) for(int xx=-6;xx<=6;xx++){
        float dd=sqrtf((float)(xx*xx+yy*yy)); float cov=5.2f-dd; if(cov<=0) continue; if(cov>1) cov=1;
        int dx=x+4+xx; if(dx>=0&&dx<313){ uint32_t a=(uint32_t)(cov*255.0f); buf[(cy+yy)*313+dx]=(a<<24)|0x00C88A5E; }
      }
    } else {
    for(int yy=0;yy<g.h && yy<78;yy++) for(int xx=0;xx<g.w;xx++){
      int dx=x+xx; if(dx<0||dx>=313) continue;
      buf[yy*313+dx]=g.data[yy*g.w+xx];
    }
    }
    x+=(i==2?8:g.w)+(i==2?2:2);
  }
  lv_obj_invalidate(s_time_canvas);
  if(s_aod_time_canvas){ uint32_t *ab=(uint32_t*)lv_canvas_get_buf(s_aod_time_canvas); if(ab){ memset(ab,0,313*78*4); int ax=(313-total)/2; for(int i=0;i<5;i++){ const V52Glyph &g=v52_glyphs[idx[i]]; if(idx[i]==10){ for(int cy:{25,53}) for(int yy=-6;yy<=6;yy++) for(int xx=-6;xx<=6;xx++){ float dd=sqrtf((float)(xx*xx+yy*yy)); float cov=5.2f-dd; if(cov<=0) continue; if(cov>1) cov=1; int dx=ax+4+xx; if(dx>=0&&dx<313) ab[(cy+yy)*313+dx]=((uint32_t)(cov*255.0f)<<24)|0x008C5E3C; } } else { for(int yy=0;yy<g.h&&yy<78;yy++) for(int xx=0;xx<g.w;xx++){ int dx=ax+xx; if(dx<0||dx>=313) continue; uint32_t p=g.data[yy*g.w+xx]; uint32_t a=(p>>24)&255; ab[yy*313+dx]=(a<<24)|0x008C5E3C; } } ax+=(i==2?8:g.w)+(i==2?2:2); } lv_obj_invalidate(s_aod_time_canvas); } }
}
void set_second(int sec){
  if(sec<0) { sec=0; }
  if(sec>59) { sec=59; }
  if(!s_tick_buf) return;
  memset(s_tick_buf,0,410*502*4);
  int n=sec*2; if(n>v52_tick_n-1) n=v52_tick_n-1;
  for(int c=0;c<=n;c++){
    const V52TickComp &cp=v52_tick_comps[c];
    for(int j=0;j<cp.count;j++){
      const V52TickPix &p=v52_tick_pix[cp.start+j];
      if(p.x<0||p.x>=410||p.y<0||p.y>=502) continue;
      uint16_t src=v52_bg_rgb565[p.y*410+p.x];
      int r=((src>>11)&31)*8, g=((src>>5)&63)*4, b=(src&31)*8;
      r+=24; g+=16; b+=12; if(r>255)r=255; if(g>255)g=255; if(b>255)b=255;
      s_tick_buf[p.y*410+p.x]=0xFF000000u|((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)b;
    }
  }
  if(s_tick_canvas) lv_obj_invalidate(s_tick_canvas);
}
void set_status(const char *text){
  if(!s_status) return;
  bool on=text&&text[0];
  if(on){ lv_label_set_text(s_status,text); lv_obj_clear_flag(s_status,LV_OBJ_FLAG_HIDDEN); if(s_sub_cover) lv_obj_clear_flag(s_sub_cover,LV_OBJ_FLAG_HIDDEN); }
  else lv_obj_add_flag(s_status,LV_OBJ_FLAG_HIDDEN);
}
void set_subtitle(const char *text){
  bool on = text && text[0];
  for(int i=0;i<3;i++){ if(!s_circles[i]) continue; if(on) lv_obj_add_flag(s_circles[i],LV_OBJ_FLAG_HIDDEN); else lv_obj_clear_flag(s_circles[i],LV_OBJ_FLAG_HIDDEN); }
  if(s_arc){ if(on) lv_obj_add_flag(s_arc,LV_OBJ_FLAG_HIDDEN); else lv_obj_clear_flag(s_arc,LV_OBJ_FLAG_HIDDEN); }
  if(s_wi){ if(on) lv_obj_add_flag(s_wi,LV_OBJ_FLAG_HIDDEN); else lv_obj_clear_flag(s_wi,LV_OBJ_FLAG_HIDDEN); }
  if(s_ai){ if(on) lv_obj_add_flag(s_ai,LV_OBJ_FLAG_HIDDEN); else lv_obj_clear_flag(s_ai,LV_OBJ_FLAG_HIDDEN); }
  if(!s_subtitle) return;
  if(s_sub_cover){ if(on) lv_obj_clear_flag(s_sub_cover,LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(s_sub_cover,LV_OBJ_FLAG_HIDDEN); }
  if(!on){ lv_label_set_text(s_subtitle,""); lv_obj_add_flag(s_subtitle,LV_OBJ_FLAG_HIDDEN); return; }
  char buf[512]; size_t o=0; int chars=0, lines=0; const char *p=text;
  while(*p && o+4<sizeof(buf)){
    if(*p=='\n'){
      if(lines>=2) break;
      buf[o++]='\n'; lines++; chars=0; p++; continue;
    }
    if((*p & 0xC0)!=0x80){
      if(chars>=15){ if(lines>=2) break; buf[o++]='\n'; lines++; chars=0; }
      chars++;
    }
    buf[o++]=*p++;
  }
  buf[o]=0;
  lv_label_set_text(s_subtitle,buf); lv_obj_clear_flag(s_subtitle,LV_OBJ_FLAG_HIDDEN);

}
void set_battery(int percent){ if(s_aod_batt && percent>=0){ char ab[16]; snprintf(ab,sizeof(ab),"%d%%",percent); lv_label_set_text(s_aod_batt,ab); } if(s_batt && percent>=0){ char b[16]; snprintf(b,sizeof(b),"%d",percent); lv_label_set_text(s_batt,b); if(s_arc) lv_arc_set_value(s_arc, percent); } }
void pause(bool on){s_paused=on;}
}
