
#include "eye_ui.h"
#include "eye_raster.h"
#include "arduino_compat.h"
#include <esp_heap_caps.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>

namespace eyeui {
using namespace motion;
static constexpr int LCD_W=410, LCD_H=502, EYE_CY=328;
static lv_obj_t *canvas[2]={}, *clock_chars[5]={}, *clock_box=nullptr, *caption=nullptr;
static uint32_t *pixels[2]={};
static raster::Atlas *atlas=nullptr;
static Player player;
static Cue sequence[3],reaction{};
static uint32_t cueAt=0;
static int cueCount=0;
static std::atomic<State> requestedState{ST_IDLE};
static std::atomic<Expr> requestedExpr{EX_COUNT}, requestedGesture{EX_COUNT};
static std::atomic<int> level{0};
static Expr replyExpr=EX_COUNT;
static float replyMix=0;
static Expr explicitExpr=EX_NEUTRAL, gesture=EX_NEUTRAL;
static uint32_t exprAt=0, gestureAt=0;
static float idleMix=0, listenMix=0, thinkMix=0, typeKick=0;
static uint32_t blinkAt=0, nextBlink=0, blinkDuration=0;
static bool blinkRequested=false;
static uint32_t wander_at=0;
static float wander_x=0, wander_y=0;

static float micro_x=0, micro_y=0;
static uint32_t micro_at=0;
static bool paused=false, charging=false;

struct Spring {
  float p = 0.0f;
  float v = 0.0f;
};

static Spring gx, gy, stretch_x, stretch_y;

static State st = ST_IDLE;
static uint32_t st_enter = 0;
static uint32_t now_ms = 0;
static uint32_t last_tick = 0;
static uint32_t tick_acc_us = 0;   

static float amp = 0.0f;          


static float imu_x=0,imu_y=0,gyro_lp_x=0,gyro_lp_y=0;
static float roll_now=0,pitch_now=0,roll_ref=0,pitch_ref=0;
static bool pose_valid=false;
static bool shaking=false;
static uint32_t shake_last=0, last_hit=0, last_spin=0;
static unsigned shake_hits=0;
static float prev_ax=0,prev_ay=0,prev_az=0,prev_gx=0,prev_gy=0,prev_gz=0;
static uint32_t snap_cand_at = 0;    
static uint32_t snap_cool    = 0;    
#define GAZE_SIGN_X   (+1.0f)   
#define GAZE_SIGN_Y   (-1.0f)   
#define GAZE_PX_PER_DEG   1.05f 
#define GAZE_DEAD_DEG     1.5f  
#define LOCK_LIMIT_X      30.0f
#define LOCK_LIMIT_Y      22.0f

static float lock_x = 0.0f, lock_y = 0.0f;   
static float touch_x = 0.0f, touch_y = 0.0f;
static uint32_t touch_until = 0;
static int sound_x=0;
static uint32_t sound_at=0;
static uint32_t lock_ms = 0;

static inline float lock_dt() {
  const uint32_t t = lv_tick_get();
  if (!lock_ms) { lock_ms = t; return 0.04f; }
  float dt = (float)(t - lock_ms) * 0.001f;
  lock_ms = t;
  if (dt < 0.008f) dt = 0.008f;      
  if (dt > 0.120f) dt = 0.120f;      
  return dt;
}
static bool imu_ready = false;



static void rebase() {
  roll_ref=roll_now;
  pitch_ref=pitch_now;
  lock_x=lock_y=0;
}


static int8_t burn_x = 0, burn_y = 0;
static uint32_t burn_at = 0;

static uint32_t frame_count = 0;
static uint32_t bake_count = 0;


struct CharFx {
  int16_t ty;
  int16_t ty_target;
  uint8_t opa;
  uint8_t opa_target;
  int16_t ty_drawn;
  uint8_t opa_drawn;
};
static CharFx cfx[5];

static char clock_str[6] = "--:--";
static bool  clock_on = false;      
static float clock_vis = 0.0f;      

static uint32_t clock_reveal_at = 0;
#define CLOCK_CHAR_STAGGER 55u
static bool wrist_raised=false;  
static uint32_t wrist_low_at = 0;   
static char cap_buf[200];
static int cap_len = 0;
static int cap_shown = 0;
static uint32_t cap_next_char = 0;
static uint32_t cap_expire = 0;
static float cap_ty = 8.0f;       
static float cap_opa = 0.0f;

static inline float clampf(float v, float lo, float hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

static inline float clamp01(float v) { return clampf(v, 0.0f, 1.0f); }

static inline int clampi(int v, int lo, int hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

static void *psram_alloc(size_t bytes) {
  void *p = heap_caps_aligned_alloc(32, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) p = heap_caps_aligned_alloc(32, bytes, MALLOC_CAP_8BIT);
  return p;
}

static void create_text(lv_obj_t *scr) {
  caption = lv_label_create(scr);
  lv_obj_set_width(caption, 320);
  lv_obj_set_height(caption, 56);
  lv_label_set_long_mode(caption, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_font(caption, &lv_font_montserrat_16, 0);
  lv_obj_set_style_text_color(caption, lv_color_hex(0x8FE8A8), 0);
  lv_obj_set_style_text_align(caption, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_opa(caption, 0, 0);
  lv_obj_align(caption, LV_ALIGN_BOTTOM_MID, 0, -104);
  lv_label_set_text(caption, "");
  lv_obj_add_flag(caption, LV_OBJ_FLAG_HIDDEN);

  clock_box = lv_obj_create(scr);
  lv_obj_remove_style_all(clock_box);
  lv_obj_set_size(clock_box, 220, 46);
  lv_obj_align(clock_box, LV_ALIGN_BOTTOM_MID, 0, -46);
  lv_obj_set_flex_flow(clock_box, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(clock_box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(clock_box, 1, 0);
  lv_obj_clear_flag(clock_box, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_clear_flag(clock_box, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(clock_box, LV_OBJ_FLAG_OVERFLOW_VISIBLE);  
  lv_obj_add_flag(clock_box, LV_OBJ_FLAG_HIDDEN);

  for (int i = 0; i < 5; ++i) {
    lv_obj_t *l = lv_label_create(clock_box);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_34, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(0xBFFFCD), 0);
    lv_obj_set_style_opa(l, 0, 0);
    lv_obj_set_style_translate_y(l, 10, 0);
    lv_label_set_text(l, i == 2 ? ":" : "0");
    clock_chars[i] = l;
    cfx[i].ty = 10;
    cfx[i].ty_target = 0;
    cfx[i].opa = 0;
    cfx[i].opa_target = 255;
    cfx[i].ty_drawn = -999;
    cfx[i].opa_drawn = 0;
  }
}






void init() {
  lv_obj_t *scr=lv_screen_active();
  lv_obj_set_style_bg_color(scr,lv_color_hex(0xF2EBDD),0);
  lv_obj_set_style_bg_opa(scr,LV_OPA_COVER,0);
  lv_obj_clear_flag(scr,LV_OBJ_FLAG_SCROLLABLE);
  void *mem=psram_alloc(sizeof(raster::Atlas));
  if (mem) {
    atlas=new(mem) raster::Atlas;
    atlas->init();
    for (int i=0;i<2;i++) {
      const int n=raster::size;
      pixels[i]=(uint32_t*)psram_alloc(n*n*4);
      if (!pixels[i]) continue;
      memset(pixels[i],0,n*n*4);
      auto *c=canvas[i]=lv_canvas_create(scr);
      lv_obj_remove_style_all(c);
      lv_canvas_set_buffer(c,pixels[i],n,n,LV_COLOR_FORMAT_ARGB8888);
      lv_obj_set_size(c,n,n);
      lv_obj_clear_flag(c,LV_OBJ_FLAG_SCROLLABLE);
      lv_obj_clear_flag(c,LV_OBJ_FLAG_CLICKABLE);
    }
  }
  if (!canvas[0] || !canvas[1]) printf("[eye] canvas allocation failed\n");
  create_text(scr);
  now_ms=last_tick=st_enter=lv_tick_get();
  player.started=now_ms;
  wander_at=now_ms+random(2000,3001);
  nextBlink=now_ms+random(3000,6001);
  tick();
  lv_timer_create([](lv_timer_t *) {
    if (paused) return;
    uint32_t start=micros();
    tick();
    tick_acc_us+=micros()-start;
  },16,nullptr);
}


void set_state(State s) { requestedState.store(s); }
State state() { return requestedState.load(); }
void set_expr(Expr e) {
  if (e>=EX_COUNT) return;
  if (e==EX_SHAKE || e==EX_SNAP) requestedGesture.store(e);
  else requestedExpr.store(e);
}
void set_amplitude(float a) { level.store(int(clamp01(a)*1000)); }


void set_reply_expression(Expr e) {
  replyExpr=e;
  if (e!=EX_COUNT) {
    gesture=explicitExpr=EX_NEUTRAL;
    requestedGesture.store(EX_COUNT);
    requestedExpr.store(EX_COUNT);
    set_state(ST_SPEAK);
  }
}
void typing_pulse() { typeKick=1; }
void play(const Cue *poses,int n) {
  cueCount=0;
  if (!poses || n<1 || n>3 || paused || state()!=ST_ARMED || shaking ||
      replyExpr!=EX_COUNT || explicitExpr!=EX_NEUTRAL || gesture!=EX_NEUTRAL) return;
  for(int i=0;i<n;++i) sequence[i]=poses[i];
  cueCount=n;
  cueAt=lv_tick_get();
}
void blink_now() { blinkRequested=true; }
void note_touch() { if (st==ST_ARMED) st_enter=lv_tick_get(); }
void set_charging(bool on) { charging=on; }

static void apply_state(State s) {
  if (st==s) return;
  st=s;
  st_enter=now_ms;
  wrist_low_at=0;
  if (s==ST_ARMED) {
    wrist_raised=false;
    rebase();
    wander_at=now_ms+random(2000,3001);
    micro_at=now_ms+500;
    wander_x=wander_y=micro_x=micro_y=0;
  }
  if (s!=ST_LISTEN) amp=0;
  if (s!=ST_SPEAK) typeKick=0;
}

static void clock_reveal() {
  clock_reveal_at = now_ms;        
  for (int i = 0; i < 5; ++i) {
    cfx[i].ty = 14;                
    cfx[i].ty_target = 0;
    cfx[i].opa = 0;
    cfx[i].opa_target = 255;
  }
}

void set_clock_text(const char *hhmm) {
  if (!hhmm || strlen(hhmm) < 5) return;
  bool changed = false;
  for (int i = 0; i < 5; ++i) {
    if (clock_str[i] != hhmm[i]) changed = true;
    clock_str[i] = hhmm[i];
  }
  clock_str[5] = 0;
  if (!changed) return;

  for (int i = 0; i < 5; ++i) {
    char one[2] = {clock_str[i], 0};
    lv_label_set_text(clock_chars[i], one);
  }
  if (clock_on) clock_reveal();   
}

void type_char(char c) {
  typing_pulse();
  if (cap_len >= (int)sizeof(cap_buf) - 1) return;
  cap_buf[cap_len++] = c;
  cap_buf[cap_len] = 0;
  cap_expire = now_ms + 9000;
  cap_opa = clamp01(cap_opa + 0.0f);
}

void reply_end() {
  if (cap_len == 0) return;
  cap_expire = now_ms + 4000;
}


void say(const char *s) {
  cap_len = 0;
  cap_shown = 0;
  cap_buf[0] = 0;
  lv_label_set_text(caption, "");
  if (!s) return;
  while (*s && cap_len < (int)sizeof(cap_buf) - 1) cap_buf[cap_len++] = *s++;
  cap_buf[cap_len] = 0;
  cap_expire = now_ms + 9000;
}

void sound_glance(int x) {
  const uint32_t now=lv_tick_get();
  if (!x) { sound_x=0; return; }
  if (paused || state()!=ST_ARMED || shaking || int32_t(touch_until-now)>0) return;
  sound_x=clampi(x,-26,26);
  sound_at=now;
  rebase();
}

void look_at(int x, int y) {
  sound_x=0;
  
  touch_x = (float)clampi((x - LCD_W / 2) * 26 / (LCD_W / 2), -26, 26);
  touch_y = (float)clampi((y - EYE_CY) * 16 / (LCD_H / 2), -16, 16);
  touch_until = lv_tick_get() + 140;
  wander_at = lv_tick_get() + random(2000,3001);
  wander_x=wander_y=micro_x=micro_y=0;
  if (state()==ST_IDLE) set_state(ST_ARMED);
}
void set_eye_alpha(uint8_t a) {
  for (int i = 0; i < 2; ++i) {
    if (canvas[i]) lv_obj_set_style_opa(canvas[i], (lv_opa_t)a, 0);
  }
}


void set_paused(bool p) {
  if (p==paused) return;
  paused=p;
  cueCount=0;
  if (paused) {
    reaction={};
    set_state(ST_IDLE);
    st=ST_IDLE;
    player=Player{};
    explicitExpr=gesture=EX_NEUTRAL;
    requestedExpr.store(EX_COUNT);
    requestedGesture.store(EX_COUNT);
    sound_x=0;
    snap_cand_at=shake_hits=blinkDuration=touch_until=0;
    blinkRequested=false;
    idleMix=listenMix=thinkMix=typeKick=amp=0;
    gx=gy=stretch_x=stretch_y=Spring{};
    imu_x=imu_y=gyro_lp_x=gyro_lp_y=0;
    lock_x=lock_y=0;
    lock_ms=0;
    imu_ready=pose_valid=shaking=false;
    last_hit=shake_last=last_spin=0;
    prev_gx=prev_gy=prev_gz=0;
  } else {
    now_ms=last_tick=lv_tick_get();
    if (state()==ST_IDLE) set_state(ST_ARMED);
    player.started=now_ms;
    nextBlink=now_ms+random(3000,6001);
    tick();
  }
  for (auto *c : canvas) if (c) {
    if (p) lv_obj_add_flag(c,LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(c,LV_OBJ_FLAG_HIDDEN);
  }
}

void imu_sample(float ax, float ay, float az,
                float gxr, float gyr, float gzr) {
  if (paused) return;
  
  const float dt0 = lock_dt();
  
  {
    const float kg = 1.0f - expf(-dt0 / 0.09f);
    gyro_lp_x += (gxr - gyro_lp_x) * kg;
    
    
    const float pitch_rate=(ay*gzr-az*gyr)/std::max(.2f,sqrtf(ay*ay+az*az));
    gyro_lp_y += (GAZE_SIGN_Y * pitch_rate - gyro_lp_y) * kg;
    imu_x = clampf(gyro_lp_x * 0.18f, -18.0f, 18.0f);
    imu_y = clampf(gyro_lp_y * 0.18f, -14.0f, 14.0f);
  }
  const float amag=sqrtf(ax*ax+ay*ay+az*az);
  
  
  if (fabsf(amag-1.f)<.26f) {
    
    const float roll  = atan2f(ay, sqrtf(ax * ax + az * az + 1e-4f)) * 57.29578f;
    const float pitch = atan2f(ax, sqrtf(ay * ay + az * az + 1e-4f)) * 57.29578f;
    roll_now=roll;
    pitch_now=pitch;
    if (!pose_valid) { pose_valid=true; rebase(); }
    float rx=GAZE_SIGN_X*(roll-roll_ref);
    float ry=GAZE_SIGN_Y*(pitch-pitch_ref);
    rx=copysignf(std::max(0.f,fabsf(rx)-GAZE_DEAD_DEG),rx);
    ry=copysignf(std::max(0.f,fabsf(ry)-GAZE_DEAD_DEG),ry);
    const float tx = clampf(rx * GAZE_PX_PER_DEG, -LOCK_LIMIT_X, LOCK_LIMIT_X);
    const float ty = clampf(ry * GAZE_PX_PER_DEG, -LOCK_LIMIT_Y, LOCK_LIMIT_Y);
    const float k = 1.0f - expf(-dt0 / 0.12f);   
    lock_x += (tx - lock_x) * k;
    lock_y += (ty - lock_y) * k;
  }


  const uint32_t now=lv_tick_get();
  const float shock=fabsf(amag-1);
  const float spin=std::max({fabsf(gxr),fabsf(gyr),fabsf(gzr)});
  const float da=std::max({fabsf(ax-prev_ax),fabsf(ay-prev_ay),fabsf(az-prev_az)});
  const bool reversal=now-last_spin<240 && gxr*prev_gx+gyr*prev_gy+gzr*prev_gz < -9000.f;
  const bool accel_turn=da>1.1f && (shock>.18f || ax*prev_ax+ay*prev_ay+az*prev_az<-.15f);
  
  const bool impact=imu_ready && (shock>1.15f || accel_turn || (spin>170 && reversal));
  prev_ax=ax; prev_ay=ay; prev_az=az;
  if (spin>170) { prev_gx=gxr; prev_gy=gyr; prev_gz=gzr; last_spin=now; }
  imu_ready=true;
  if (now-last_hit>320) shake_hits=0;
  if (impact && (!shake_hits || now-last_hit>=55)) {
    last_hit=now;
    ++shake_hits;
    if (shake_hits>=3 || (shake_hits>=2 && snap_cand_at)) {
      shaking=true;
      snap_cand_at=0;
    } else if (shock>3 && shake_hits==1 && now-snap_cool>1500) {
      snap_cand_at=now;
    }
  }
  if (shaking && (impact || shock>.48f || spin>120)) {
    shake_last=now;
    if (st==ST_ARMED) st_enter=now;
  }
  if (snap_cand_at && now-snap_cand_at>=250) {
    snap_cand_at=0;
    if (shock<.5f) { snap_cool=now; set_expr(EX_SNAP); }
  }

  
  if (!shaking && state()==ST_ARMED && gesture==EX_NEUTRAL && requestedGesture.load()==EX_COUNT) {
    if (fabsf(az)>.65f && shock<.15f) wrist_raised=true;
    if (wrist_raised && fabsf(az)<.16f && fabsf(ax)>.8f && shock<.15f && int32_t(now-touch_until)>=0) {
      if (!wrist_low_at) {
        wrist_low_at = now_ms;
      } else if (now_ms - wrist_low_at > 500) {
        wrist_low_at = 0;
        set_state(ST_IDLE);
      }
    } else {
      wrist_low_at = 0;
    }
  } else {
    wrist_low_at = 0;
  }

}

uint32_t tick_us() { return tick_acc_us; }
void reset_tick_us() { tick_acc_us = 0; }

uint32_t frames() { return frame_count; }
uint32_t bakes() { return bake_count; }
static void update_burn_in() {
  if (!burn_at) { burn_at=now_ms+45000; return; }
  if (int32_t(now_ms-burn_at)<0) return;
  burn_at = now_ms + 45000;
  burn_x = (int8_t)random(-2, 3);
  burn_y = (int8_t)random(-2, 3);
}
static void update_text(uint32_t dt) {
  
  clock_vis += ((clock_on ? 1.0f : 0.0f) - clock_vis) *
               (clock_on ? 0.34f : 0.62f);
  if (!clock_on && clock_vis < 0.02f) clock_vis = 0.0f;
  if (clock_on && clock_vis > 0.98f) clock_vis = 1.0f;
  const int vis = (int)lroundf(clock_vis * 255.0f);

  
  for (int i = 0; i < 5; ++i) {
    CharFx &f = cfx[i];
    
    if (clock_on && (uint32_t)(now_ms - clock_reveal_at) < (uint32_t)i * CLOCK_CHAR_STAGGER) {
      if (f.ty_drawn != 14) {
        lv_obj_set_style_translate_y(clock_chars[i], 14, 0);
        f.ty_drawn = 14;
        f.ty = 14;
      }
      if (f.opa_drawn != 0) {
        lv_obj_set_style_opa(clock_chars[i], 0, 0);
        f.opa_drawn = 0;
        f.opa = 0;
      }
      continue;
    }
    if (f.ty != f.ty_target) {
      f.ty += (int16_t)((f.ty_target - f.ty) * 0.34f);
      if (f.ty - f.ty_target < 1 && f.ty_target - f.ty < 1) f.ty = f.ty_target;
    }
    const int tgt = clock_on ? (int)((f.opa_target * vis) / 255) : 0;
    if (f.opa != tgt) {
      int o = f.opa + (int)((tgt - f.opa) * 0.34f);
      if (o == f.opa) o = tgt;
      f.opa = (uint8_t)o;
    }
    if (f.ty != f.ty_drawn) {
      lv_obj_set_style_translate_y(clock_chars[i], f.ty, 0);
      f.ty_drawn = f.ty;
    }
    if (f.opa != f.opa_drawn) {
      lv_obj_set_style_opa(clock_chars[i], (lv_opa_t)f.opa, 0);
      f.opa_drawn = f.opa;
    }
  }

  
  if (cap_shown < cap_len && now_ms >= cap_next_char) {
    const int step = 1 + (cap_len - cap_shown) / 24;
    cap_shown = clampi(cap_shown + step, 0, cap_len);
    cap_next_char = now_ms + 22;
    lv_label_set_text(caption, cap_buf);
  }

  if (cap_len > 0 && now_ms > cap_expire) {
    cap_len = 0;
    cap_shown = 0;
    cap_buf[0] = 0;
    lv_label_set_text(caption, "");
    
  }

  const float cap_target_ty = (cap_len > 0) ? 0.0f : 8.0f;
  const float cap_target_opa = (cap_len > 0) ? 210.0f : 0.0f;
  cap_ty += (cap_target_ty - cap_ty) * 0.18f;
  cap_opa += (cap_target_opa - cap_opa) * 0.18f;
  
  static int cap_ty_drawn = -999, cap_opa_drawn = -1;
  const int ty_now = (int)lroundf(cap_ty);
  const int opa_now = (int)lroundf(cap_opa);
  if (ty_now != cap_ty_drawn) {
    lv_obj_set_style_translate_y(caption, ty_now, 0);
    cap_ty_drawn = ty_now;
  }
  if (opa_now != cap_opa_drawn) {
    lv_obj_set_style_opa(caption, (lv_opa_t)opa_now, 0);
    cap_opa_drawn = opa_now;
  }

  (void)dt;
}

static Expr active_expression() {
  Expr command=requestedExpr.exchange(EX_COUNT);
  if (command!=EX_COUNT) {
    explicitExpr=command;
    exprAt=now_ms;
  }
  if (shaking) {
    if (now_ms-shake_last<1000) return EX_SHAKE;
    shaking=false;
    shake_hits=0;
    exprAt=now_ms;
    rebase();
    wander_at=now_ms+random(2000,3001);
  }
  Expr action=requestedGesture.exchange(EX_COUNT);
  if (replyExpr!=EX_COUNT && st==ST_SPEAK) return replyExpr;
  if (action!=EX_COUNT) {
    gesture=action;
    gestureAt=now_ms;
    if (st==ST_ARMED) st_enter=now_ms;
  }
  if (gesture!=EX_NEUTRAL) {
    if (now_ms-gestureAt<spec(gesture).hold+std::max<uint16_t>(90,spec(gesture).enter)) return gesture;
    gesture=EX_NEUTRAL;
    exprAt=now_ms; 
  }
  if (explicitExpr!=EX_NEUTRAL) {
    const auto &s=spec(explicitExpr);
    if (!s.hold || player.target!=explicitExpr || now_ms-exprAt<s.hold+player.tr.duration)
      return explicitExpr;
    explicitExpr=EX_NEUTRAL;
  }
  if (st==ST_LISTEN) return EX_LISTEN;
  if (st==ST_THINK) return EX_THINKING;
  return EX_NEUTRAL;
}



static void spring(Spring &g,float target,float hz,float damping,float dt) {
  float w=6.2831853f*hz;
  g.v+=(w*w*(target-g.p)-2*damping*w*g.v)*dt;
  g.p+=g.v*dt;
}

static void glance() {
  if (int32_t(now_ms-wander_at)>=0) {
    rebase();
    
    float angle=random(360)*.01745329252f;
    float radius=random(14,24);
    float x=radius*cosf(angle), y=radius*.75f*sinf(angle);
    if (hypotf(x-gx.p,y-gy.p)<10) { x=-x; y=-y; }
    wander_x=x;
    wander_y=y;
    wander_at=now_ms+random(2000,3001);
  }
  if (int32_t(now_ms-micro_at)>=0) {
    micro_x=random(-15,16)*.1f;
    micro_y=random(-9,10)*.1f;
    micro_at=now_ms+random(440,1030);
  }
}

static void gaze(Expr e,uint32_t elapsed) {
  bool locked=e==EX_DEAD || e==EX_FOCUS || e==EX_SHAKE || e==EX_SNAP;
  float tx=0,ty=0;
  if (locked || st!=ST_ARMED || now_ms-sound_at>=520) sound_x=0;
  if (!locked && (st==ST_ARMED || st==ST_IDLE)) {
    if (int32_t(touch_until-now_ms)>0) {
      tx=touch_x;
      ty=touch_y;
    } else if (sound_x) {
      tx=sound_x;
      ty=-2;
    } else {
      
      
      const float age=now_ms-lock_ms;
      float kick=age<70 ? 1 : expf(-(age-70)/90.f);
      if (reaction.face!=EX_NEUTRAL) {
        
        const bool directed=reaction.x || reaction.y;
        tx=directed?reaction.x:wander_x+micro_x;
        ty=directed?reaction.y:wander_y+micro_y;
      } else if (e==EX_NEUTRAL && (st==ST_ARMED || !charging) && !player.moving(now_ms)) {
        glance();
        tx=wander_x+micro_x;
        ty=wander_y+micro_y;
      }
      tx+=lock_x+imu_x*kick;
      ty+=lock_y+imu_y*kick;
    }
  }
  tx=clampf(tx,-32,32);
  ty=clampf(ty,-24,24);
  const int steps=std::max(1,int((elapsed+7)/8));
  float dt=elapsed*.001f/steps;
  for (int n=0;n<steps;n++) {
    spring(gx,tx,4.8f,.68f,dt);
    spring(gy,ty,4.8f,.68f,dt);
    gx.p=clampf(gx.p,-34,34);
    gy.p=clampf(gy.p,-26,26);
    
    
    float vx=std::min(1.f,fabsf(gx.v)/285.f);
    float vy=std::min(1.f,fabsf(gy.v)/235.f);
    spring(stretch_x,.19f*vx-.115f*vy,6.8f,.37f,dt);
    spring(stretch_y,.18f*vy-.13f*vx,6.8f,.37f,dt);
  }
}

static float fraction(float x) { return x-roundf(x); }
static bool same_sprite(const raster::ProjectedEye &p,const raster::ProjectedEye &q) {
  
  return p.shape==q.shape &&
         fabsf(p.xx-q.xx)<.005f && fabsf(p.xy-q.xy)<.005f &&
         fabsf(p.yx-q.yx)<.005f && fabsf(p.yy-q.yy)<.005f &&
         fabsf(p.kx-q.kx)<.00015f && fabsf(p.ky-q.ky)<.00015f &&
         fabsf(fraction(p.x)-fraction(q.x))<.24f && fabsf(fraction(p.y)-fraction(q.y))<.24f &&
         fabsf(p.sx-q.sx)<.55f && fabsf(p.sy-q.sy)<.55f &&
         fabsf(p.rot-q.rot)<.35f && fabsf(p.top-q.top)<.25f && fabsf(p.bottom-q.bottom)<.25f &&
         fabsf(p.tilt-q.tilt)<.35f && fabsf(p.bend-q.bend)<.25f &&
         fabsf(p.lowerBend-q.lowerBend)<.25f && fabsf(p.glow-q.glow)<2 && fabsf(p.lite-q.lite)<1;
}

static void render(Frame f, float open) {
  static raster::ProjectedEye cached[2];
  static bool valid[2]={};
  static int x[2]={}, y[2]={};
  const bool locked=player.target==EX_FOCUS || player.target==EX_DEAD;
  const bool fixed=locked && !player.moving(now_ms);
  if (!fixed) {
    for (Eye &eye:f.eye) {
      eye.sx*=1+clampf(stretch_x.p,-.14f,.21f);
      eye.sy*=1+clampf(stretch_y.p,-.16f,.20f);
    }
  }
  for (int i=0;i<2;i++) {
    if (!canvas[i]) continue;
    auto p=raster::place(f,i,fixed ? 0 : gx.p,fixed ? 0 : gy.p);
    p.sy=std::max(7.f,p.sy*open);
    int left=lroundf(p.x)-raster::size/2+(locked ? 0 : burn_x);
    int top=lroundf(p.y)-raster::size/2+(locked ? 0 : burn_y);
    if (left!=x[i] || top!=y[i]) {
      lv_obj_set_pos(canvas[i],left,top);
      x[i]=left; y[i]=top;
    }
    if (!valid[i] || !same_sprite(p,cached[i])) {
      atlas->draw(pixels[i],p);
      lv_obj_invalidate(canvas[i]);
      cached[i]=p; valid[i]=true;
      ++bake_count;
    }
  }
}

void tick() {
  if (paused) return;
  now_ms=lv_tick_get();
  uint32_t dt=std::min<uint32_t>(200,now_ms-last_tick);
  last_tick=now_ms;
  apply_state(state());
  if (st==ST_ARMED && now_ms-st_enter>10000 && gesture==EX_NEUTRAL && requestedGesture.load()==EX_COUNT) set_state(ST_IDLE);
  update_text(dt);
  update_burn_in();
  Expr e=active_expression();
  reaction={};
  if (e!=EX_NEUTRAL || st!=ST_ARMED || replyExpr!=EX_COUNT) cueCount=0;
  uint32_t elapsed=now_ms-cueAt;
  for (int i=0;i<cueCount;i++) {
    if (elapsed<sequence[i].ms) {
      reaction=sequence[i];
      e=reaction.face;
      break;
    }
    elapsed-=sequence[i].ms;
    if (i+1==cueCount) cueCount=0;
  }
  if (e!=player.target) {
    player.change(e,now_ms);
    nextBlink=now_ms+random(3000,6001);
    if (e==EX_DEAD || e==EX_SHAKE || e==EX_CRY) blinkDuration=0;
  }
  Frame frame=player.sample(now_ms);
  uint32_t age=player.age(now_ms);
  gaze(e,dt);

  const bool fixed=e==EX_FOCUS || e==EX_DEAD || e==EX_SHAKE || e==EX_SNAP;
  float follow=1-expf(-float(dt)/64.f);
  replyMix+=((replyExpr!=EX_COUNT && st==ST_SPEAK ? 1.f : 0.f)-replyMix)*follow;
  for (auto &p:frame.eye) p.y-=12*replyMix;
  idleMix+=((!fixed && st==ST_IDLE ? 1.f : 0.f)-idleMix)*follow;
  listenMix+=((!fixed && st==ST_LISTEN ? 1.f : 0.f)-listenMix)*follow;
  thinkMix+=((!fixed && st==ST_THINK ? 1.f : 0.f)-thinkMix)*follow;
  const float signal=level.exchange(0)*.001f;
  amp+=(signal-amp)*(signal>amp ? .7f : .15f);
  if (!fixed) {
    if (st==ST_LISTEN && e!=EX_LISTEN) frame.roll+=(15-frame.roll)*listenMix;
    float sweep=thinkMix*12*sinf((now_ms-st_enter)*.0045f);
    for (Eye &p : frame.eye) {
      p.top+=14*idleMix;
      p.sy+=idleMix*2*sinf(now_ms*.001f);
      p.x+=sweep;
      if (st==ST_LISTEN || e==EX_LISTEN) p.sy+=amp*19;
      if (st==ST_SPEAK) p.y-=1.6f*typeKick;
    }
  }
  typeKick*=expf(-float(dt)/40.f);

  bool blocked=e==EX_DEAD || e==EX_SHAKE || e==EX_CRY;
  bool thinking=!fixed && (e==EX_THINKING || st==ST_THINK);
  if (blinkRequested || (!blocked && !thinking && !player.moving(now_ms) &&
                        int32_t(now_ms-nextBlink)>=0)) {
    blinkAt=now_ms;
    blinkDuration=e==EX_FOCUS ? 80 : 150;
    nextBlink=now_ms+random(3000,6001);
  }
  blinkRequested=false;
  float open=blink(now_ms-blinkAt,blinkDuration);
  if (thinking && !player.moving(now_ms) && !blocked) {
    uint32_t phase=(e==EX_THINKING ? age : now_ms-st_enter)%4200;
    open=std::min(open,std::min(blink(phase,120),blink(phase-175u,120)));
  }
  render(frame,open);
  ++frame_count;
}
} 
