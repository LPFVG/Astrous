
#pragma once
#include <lvgl.h>
#include "eye_motion.h"

namespace eyeui {

void init();                                   
void tick();                                   
void set_state(State s);
State state();
void set_expr(Expr e);
void set_amplitude(float a);                   
void set_clock_text(const char *hhmm);         
void set_reply_expression(Expr e); 
void typing_pulse();
void type_char(char c);                        
void reply_end();                              
void say(const char *ascii);                   
void sound_glance(int x); 
void look_at(int x, int y);                    
void imu_sample(float ax, float ay, float az,
                float gx, float gy, float gz); 
struct Cue { Expr face; uint32_t ms; int x,y; };
void play(const Cue *poses,int n); 
void blink_now();
void set_paused(bool p);
void set_charging(bool on);
void note_touch();                             
void set_eye_alpha(uint8_t a); 
uint32_t frames();
uint32_t bakes();
uint32_t tick_us();
void reset_tick_us();                             

}  
