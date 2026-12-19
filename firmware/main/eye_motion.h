#pragma once
#include <stdint.h>

namespace eyeui {
enum State : uint8_t {
  ST_IDLE,      
  ST_ARMED,     
  ST_LISTEN,    
  ST_THINK,     
  ST_SPEAK,     
};


enum Expr : uint8_t {
  EX_NEUTRAL,
  EX_HAPPY,
  EX_ANGRY,
  EX_SAD,
  EX_SURPRISED,
  EX_SCARED,
  EX_SLEEPY,
  EX_BORED,
  EX_CONFUSED,
  EX_THINKING,
  EX_LOVE,
  EX_WINK,
  EX_DIZZY,
  EX_DEAD,
  EX_CURIOUS,
  EX_SUSPICIOUS,
  EX_EXCITED,
  EX_LISTEN,
  EX_SHAKE,        
  EX_SNAP,         
  EX_SMUG,         
  EX_PROUD,        
  EX_SHY,          
  EX_CRY,          
  EX_RELIEVED,     
  EX_PANIC,        
  EX_YAWN,         
  EX_SMIRK,        
  EX_PLEADING,     
  EX_FOCUS,        
  EX_COUNT
};


Expr expression_named(const char *name);
Expr tagged_expression(const char *text);

namespace motion {
enum Shape : uint8_t { Squircle, Circle, Up, Down, Line, Cross, Right, Left, Bar, Heart, ShapeCount };
struct Eye {
    Shape shape = Squircle;
    float top = 0, tilt = 0, bend = 0, bottom = 0, lowerBend = 0;
    float sx = 100, sy = 100, y = 0, rot = 0, glow = 100, lite = 100;
    float x = 0;
};
struct Frame {
    Eye eye[2];
    float roll = 0;  
};
struct Spec {
    const char *name;
    uint16_t enter, hold, exit;  
    Frame pose;
};
enum Path : uint8_t { T1=1, T2, T3, T4, T5, T6, T7, T8, T9, T10 };
struct Transition {
    Path path;
    uint16_t duration;
};
const Spec &spec(Expr e);
Transition route(Expr from, Expr to);
Frame hold(Expr e, uint32_t ms);
Frame blend(const Frame &from, const Frame &to, Expr a, Expr b, Transition tr, float progress);
float blink(uint32_t ms, uint32_t duration);


struct Player {
    Expr source = EX_NEUTRAL, target = EX_NEUTRAL;
    Frame first{}, current{};
    uint32_t started = 0;
    Transition tr{T1, 0};
    void change(Expr e, uint32_t now);
    Frame sample(uint32_t now);
    bool moving(uint32_t now) const { return now - started < tr.duration; }
    uint32_t age(uint32_t now) const { return moving(now) ? 0 : now - started - tr.duration; }
};
}  
}  
