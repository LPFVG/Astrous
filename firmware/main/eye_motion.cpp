#include "eye_motion.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace eyeui {
namespace motion {
namespace {
constexpr float pi = 3.14159265f;
constexpr Frame pair(Eye l, Eye r) { return {{l, r}}; }
constexpr Frame both(Eye p) { return pair(p, p); }



constexpr Spec specs[] = {
    {"neutral",    180,    0, 180, both({Squircle})},
    {"happy",      140, 2500, 180, both({Up,0,0,0,0,0,100,96,0,0,115})},
    {"angry",      120, 2500, 200, both({Squircle,26,18,0,0,0,106,94,0,14})},
    {"sad",        260, 3000, 240, both({Squircle,16,-16,0,0,0,96,88,4,-12,100,92})},
    {"surprised",   90, 1600, 200, both({Circle,0,0,0,0,0,118,118,0,0,125,106})},
    {"scared",     110, 2200, 200, both({Circle,6,0,0,12,-6,114,104,-2,0,120})},
    {"sleepy",     350,    0, 280, both({Line,0,0,0,0,0,100,100,4,0,100,82})},
    {"bored",      280,    0, 220, both({Squircle,54,0,6,10,0,100,100,2,0,70,76})},
    {"confused",   180, 2400, 180, pair({Squircle,22,-10,0,0,0,100,100,-3},
                                       {Squircle,0,0,0,0,0,94,100,3})},
    {"thinking",   180,    0, 160, both({Squircle,34,0,12,0,0,100,100,-4,0,95})},
    {"love",       160, 2600, 200, both({Heart,0,0,0,0,0,104,104,0,0,128,105})},
    {"wink",       100,  900, 140, pair({Squircle,0,0,0,0,0,100,100,0,0,106},
                                       {Line,0,0,0,0,0,100,100,6})},
    {"dizzy",      140, 2500, 220, both({Cross,0,0,0,0,0,90,90,0,0,105,88})},
    {"dead",       120,    0, 300, both({Cross,0,0,0,0,0,98,98,0,0,65,55})},
    {"curious",    150, 2400, 180, pair({Squircle,0,0,0,0,0,108,108,-2,0,112},
                                       {Squircle,10,0,0,0,0,94,100,3})},
    {"suspicious", 200, 2600, 180, both({Squircle,44,0,-8,14,0,100,100,-3,0,85,88})},
    {"excited",    100, 2200, 160, both({Up,0,0,0,0,0,112,112,-4,0,135,108})},
    {"listen",     140,    0, 160, both({Squircle,0,0,0,0,0,102,108,0,0,112,106})},
    {"shake",       80, 1200, 180, pair({Right,0,0,0,0,0,106,106,0,0,122},
                                       {Left,0,0,0,0,0,106,106,0,0,122})},
    {"snap",        80, 4000, 180, pair({Bar,0,0,0,0,0,104,100,0,0,116},
                                       {Left,0,0,0,0,0,104,100,0,0,116})},
    {"smug",       180, 2400, 180, both({Squircle,42,0,-10,18,0,104,100,0,0,112})},
    {"proud",      160, 2400, 200, both({Up,0,0,0,0,0,106,84,-6,0,122})},
    {"shy",        200, 2400, 200, both({Squircle,0,0,0,28,14,92,86,6,0,118})},
    {"cry",        150, 2500, 220, both({Down,0,0,0,0,0,100,90,5,0,105,94})},
    {"relieved",   240, 2200, 220, both({Line,0,0,-12,0,0,104,100,3,0,108})},
    {"panic",       80, 2000, 180, pair({Circle,0,0,0,0,0,118,118,0,0,125},
                                       {Circle,0,0,0,0,0,94,94,0,0,125})},
    {"yawn",       320, 1800, 300, both({Squircle,32,0,0,24,0,86,116,2,0,100,88})},
    {"smirk",      150, 2200, 180, pair({Squircle,48,12},
                                       {Squircle,16,0,0,0,0,106,100,0,-6})},
    {"pleading",   180, 2600, 200, both({Circle,18,-14,0,12,0,110,112,2,0,126})},
    {"focus",      120,    0, 160, both({Squircle,28,0,0,20,0,106,82,0,0,115,106})},
};
static_assert(sizeof(specs)/sizeof(*specs) == EX_COUNT);

enum Group { A, B, C, D, E, F };
constexpr Group groups[] = {A,B,E,D,E,E,C,C,A,A,B,B,F,F,A,A,B,A,F,F,B,B,D,D,C,E,C,B,D,A};
static_assert(sizeof(groups)/sizeof(*groups) == EX_COUNT);
struct Paths { Path same, cross; };
constexpr Paths matrix[6][6] = {
    {{T1,T1},{T2,T2},{T6,T4},{T6,T3},{T5,T5},{T8,T7}},
    {{T3,T1},{T2,T10},{T4,T4},{T7,T6},{T5,T5},{T8,T7}},
    {{T4,T1},{T2,T2},{T6,T6},{T6,T6},{T5,T5},{T8,T7}},
    {{T3,T6},{T2,T3},{T4,T4},{T6,T3},{T5,T5},{T7,T8}},
    {{T3,T1},{T2,T3},{T4,T4},{T7,T3},{T1,T8},{T8,T7}},
    {{T8,T3},{T5,T2},{T4,T4},{T7,T3},{T8,T8},{T8,T7}},
};

struct Cut { Expr a, b; Path path; uint16_t ms; };
constexpr Cut cuts[] = {
    {EX_NEUTRAL,EX_HAPPY,T2,140}, {EX_HAPPY,EX_EXCITED,T2,100},
    {EX_SAD,EX_CRY,T7,180}, {EX_SURPRISED,EX_PANIC,T8,95},
    {EX_SMUG,EX_SMIRK,T9,140}, {EX_DEAD,EX_DIZZY,T8,160},
    {EX_NEUTRAL,EX_LOVE,T10,180}, {EX_NEUTRAL,EX_WINK,T9,110},
    {EX_NEUTRAL,EX_SURPRISED,T5,90}, {EX_ANGRY,EX_RELIEVED,T4,260},
    {EX_EXCITED,EX_DEAD,T7,130}, {EX_FOCUS,EX_SHAKE,T8,90},
    {EX_SHAKE,EX_SNAP,T5,90}, {EX_PLEADING,EX_SAD,T3,220},
    {EX_YAWN,EX_SLEEPY,T6,300},
};
struct Cue { Expr a,b; Path path; };
constexpr Cue sequence[] = {
    {EX_NEUTRAL,EX_CURIOUS,T9}, {EX_CURIOUS,EX_CONFUSED,T1}, {EX_CONFUSED,EX_THINKING,T1},
    {EX_THINKING,EX_LISTEN,T1}, {EX_LISTEN,EX_FOCUS,T5}, {EX_FOCUS,EX_SUSPICIOUS,T1},
    {EX_SUSPICIOUS,EX_SMUG,T1}, {EX_SMIRK,EX_WINK,T9}, {EX_WINK,EX_HAPPY,T2},
    {EX_EXCITED,EX_LOVE,T10}, {EX_LOVE,EX_PROUD,T2}, {EX_PROUD,EX_SHY,T6},
    {EX_SHY,EX_PLEADING,T3}, {EX_CRY,EX_RELIEVED,T4}, {EX_RELIEVED,EX_BORED,T6},
    {EX_BORED,EX_YAWN,T1}, {EX_SLEEPY,EX_SURPRISED,T5}, {EX_SURPRISED,EX_SCARED,T1},
    {EX_SCARED,EX_PANIC,T8}, {EX_PANIC,EX_ANGRY,T3}, {EX_ANGRY,EX_SHAKE,T8},
    {EX_SNAP,EX_DIZZY,T8}, {EX_DIZZY,EX_DEAD,T7}, {EX_DEAD,EX_NEUTRAL,T4}
};
bool asymmetric(Expr e) {
    return e==EX_CONFUSED || e==EX_WINK || e==EX_CURIOUS || e==EX_SMIRK;
}
float unit(float t) { return std::clamp(t,0.f,1.f); }
float mix(float a,float b,float k) { return a+(b-a)*k; }
float sine(float t) { return .5f-.5f*cosf(pi*unit(t)); }
float outSine(float t) { return sinf(.5f*pi*unit(t)); }
float cubic(float t) { t=1-unit(t); return 1-t*t*t; }
float expo(float t) { return t>=1 ? 1 : 1-exp2f(-10*unit(t)); }
float back(float t) { t=unit(t)-1; return 1+t*t*(2.7f*t+1.7f); }
float bump(float t,float center,float radius) { return sine(1-fabsf(t-center)/radius); }
float wave(float t,float hz) { return sinf(2*pi*hz*t); }
float sweep(float t,float period) {
    float k=fabsf(fmodf(t/period+.25f,1.f)*2-1);
    return k<.5f ? 4*k*k-1 : 1-4*(1-k)*(1-k);
}
void scale(Eye &p,float k) { p.sx*=k; p.sy*=k; }
} 

const Spec &spec(Expr e) { return specs[e < EX_COUNT ? e : EX_NEUTRAL]; }

Transition route(Expr a, Expr b) {
    if (a>=EX_COUNT || b>=EX_COUNT) return {T1,180};
    for (const Cut &c : cuts) if (a==c.a && b==c.b) return {c.path,c.ms};
    uint16_t ms=std::max<uint16_t>(90,b==EX_NEUTRAL ? spec(a).exit : spec(b).enter);
    for (const Cue &c : sequence) if (a==c.a && b==c.b) return {c.path,ms};
    if (b==EX_LOVE) return {T10,ms};
    if (b==EX_DEAD) return {T7,ms};
    if (b==EX_SNAP || b==EX_SHAKE) return {b==EX_SNAP ? T5 : T8,ms};
    if (a==EX_SHAKE || a==EX_SNAP) return {a==EX_SHAKE ? T8 : T5,ms};
    if (asymmetric(a) || asymmetric(b)) return {T9,ms};
    bool same=true;
    for (int i=0;i<2;i++) same &= spec(a).pose.eye[i].shape==spec(b).pose.eye[i].shape;
    if (same && groups[a]==groups[b]) return {T1,ms};
    auto path=matrix[groups[a]][groups[b]];
    return {same ? path.same : path.cross,ms};
}

float blink(uint32_t ms,uint32_t duration) {
    if (ms>=duration) return 1;
    float t=float(ms)/duration;
    return 1-.92f*(t<.42f ? sine(t/.42f) : 1-sine((t-.48f)/.52f));
}

Frame hold(Expr e,uint32_t ms) {
    Frame f=spec(e).pose;
    float t=ms*.001f;
    if (e==EX_LISTEN) f.roll=15;
    if (e==EX_CONFUSED) f.roll=4*wave(t,.45f);
    if (e==EX_CURIOUS) f.roll=-7+2*wave(t,.6f);
    for (int i=0;i<2;i++) {
        Eye &p=f.eye[i];
        float side=i ? 1.f : -1.f;
        switch (e) {
        case EX_NEUTRAL: p.sy+=3*wave(t,.25f); break;
        case EX_HAPPY: p.y-=2+1.5f*wave(t,1.5f)*expf(-t*2); break;
        case EX_ANGRY: p.x=wave(t,2.6f); break;
        case EX_SAD: p.sy+=3*wave(t,1.f/6); p.y+=2*sine(t/1.4f); break;
        case EX_SCARED: p.x=1.6f*wave(t,4); scale(p,1-.035f*sine(t/.3f)); break;
        case EX_SLEEPY: p.y+=1-cosf(t*2*pi/5); break;
        case EX_BORED: p.x=6*sweep(t,9); break;
        case EX_CONFUSED: if (!i) p.sy*=1-.54f*bump(t,.81f,.095f); break;
        case EX_THINKING: p.x=9*wave(t,.23f); p.y-=4*sine(t/.75f); break;
        case EX_LOVE: {
            float phase=fmodf(t*1.2f+.16f,1.f);
            scale(p,1+.06f*bump(phase,.16f,.14f)+.043f*bump(phase,.43f,.13f)
                    -.025f*bump(phase,.3f,.09f));
            break;
        }
        case EX_WINK: if (!i) p.y-=2; break;
        case EX_DIZZY:
            p.x=3*wave(t,1.6f); p.y=3*cosf(t*2*pi*1.6f);
            p.rot=18*wave(t,1.15f); break;
        case EX_CURIOUS: scale(p,1+.06f*bump(t,.5f,.5f)); break;
        case EX_SUSPICIOUS: p.x=10*sweep(t,3); p.y+=.17f*p.x; break;
        case EX_EXCITED: p.y-=2.5f*(1-cosf(t*6*pi)); break;
        case EX_SHAKE: p.x=side*4*wave(t,11); p.sx+=7*wave(t,11); break;
        case EX_SMUG: p.y-=3*sine(t/.75f); p.x=2*wave(t,.7f); break;
        case EX_PROUD: p.y-=2*sine(t/.9f); p.sy+=2*wave(t,.28f); break;
        case EX_SHY: p.x=-8*sine(t/.6f)+2*wave(t,1.1f); p.y+=4*sine(t/.7f); break;
        case EX_CRY: p.y+=2*wave(t,5)+2*sine(t/.6f); break;
        case EX_RELIEVED: p.y+=3*sine(t/1.5f); break;
        case EX_PANIC:
            p.x=4*wave(t,8);
            p.sx=p.sy=106-side*12*cosf(t*4*pi); break;
        case EX_YAWN: {
            float stretch=bump(t,.48f,.48f), close=bump(t,1.25f,.46f);
            p.sy+=13*stretch-84*close+6*bump(t,1.67f,.13f);
            p.top-=12*stretch; p.bottom-=8*stretch; p.sx+=11*close; break;
        }
        case EX_SMIRK: p.x=5*sine(t/.5f); if (i) p.y-=3*sine(t/.36f); break;
        case EX_PLEADING:
            scale(p,1+.035f*bump(t,.6f,.6f)); p.y-=4*sine(t/.6f);
            p.sy*=blink(ms-1380u,340); break;
        default: break;
        }
    }
    return f;
}

static Eye interpolate(const Eye &a,const Eye &b,float k,bool cut) {
    return {cut ? b.shape : a.shape,
        mix(a.top,b.top,k), mix(a.tilt,b.tilt,k), mix(a.bend,b.bend,k),
        mix(a.bottom,b.bottom,k), mix(a.lowerBend,b.lowerBend,k),
        mix(a.sx,b.sx,k), mix(a.sy,b.sy,k), mix(a.y,b.y,k),
        mix(a.rot,b.rot,k), mix(a.glow,b.glow,k), mix(a.lite,b.lite,k), mix(a.x,b.x,k)};
}

Frame blend(const Frame &from,const Frame &to,Expr a,Expr b,Transition tr,float t) {
    if (t<=0) return from;
    if (t>=1) return to;
    Frame out;
    out.roll=mix(from.roll,to.roll,sine(t));
    for (int i=0;i<2;i++) {
        const Eye &l=from.eye[i], &r=to.eye[i];
        Eye &p=out.eye[i];
        float k=sine(t), cut=.5f;
        switch (tr.path) {
        case T1:
            if (b==EX_NEUTRAL && groups[a]==B) k=outSine(t);
            else if (b==EX_LISTEN) k=cubic(t);
            else if (b==EX_FOCUS) k=expo(t);
            else if (b==EX_THINKING) k=t<.5f ? 4*t*t*t : 1-4*(1-t)*(1-t)*(1-t);
            break;
        case T2: cut=.4f; k=back((t-.22f)/.78f); break;
        case T3: cut=(a==EX_PLEADING && b==EX_SAD) ? .55f : .6f; break;
        case T4: cut=.4f; k=outSine(t); break;
        case T5: cut=.35f; k=back(t); break;
        case T6: cut=.8f; break;
        case T7: cut=b==EX_CRY ? .45f : .5f; k=b==EX_DEAD ? expo((t-.3f)/.7f) : sine(t); break;
        case T8: k=a==EX_DEAD ? cubic(t) : expo(t); break;
        case T9: {
            float delay=(a==EX_SMUG ? 40.f : 50.f)/tr.duration;
            float local=unit((t-(i ? 0 : delay))/(1-delay));
            k=b==EX_CONFUSED ? cubic(local) : back(local);
            cut=(i ? 0 : delay)+(1-delay)*.5f;
            if (b==EX_WINK) { cut=60.f/tr.duration; k=back(t); }
            break;
        }
        case T10: cut=.4f; k=back((t-.12f)/.88f); break;
        }
        p=interpolate(l,r,k,t>=cut);
        switch (tr.path) {
        case T1: break;
        case T2:
            if (a==EX_HAPPY && b==EX_EXCITED) {
                float lift=t<.56f ? cubic(t/.56f) : 1-sine((t-.56f)/.44f);
                p.sx=mix(t<.56f ? l.sx : r.sx,116,lift);
                p.sy=mix(t<.56f ? l.sy : r.sy,116,lift);
                p.y=mix(t<.56f ? l.y : r.y,-6,lift);
            } else {
                float squash=bump(t,.25f,.25f);
                p.sy=mix(p.sy,b==EX_HAPPY ? 82.f : 80.f,squash);
                p.sx=mix(p.sx,112,squash);
                p.y=mix(p.y,-3,bump(t,.4f,.3f));
            }
            break;
        case T3:
            p.sy=mix(p.sy,14,t<cut ? sine(t/cut) : 1-sine((t-cut)/(1-cut)));
            break;
        case T4: {
            float end=cut+40.f/tr.duration;
            
            float closed=t<cut ? sine(t/cut) : 1-sine((t-end)/(1-end));
            p.sy=mix(p.sy,p.shape==Line ? 36.f : 8.f,closed);
            if (r.shape==Line) p.bend=mix(l.bend,r.bend,sine((t-end)/(1-end)));
            break;
        }
        case T5: {
            float peak=t<cut ? cubic(t/cut) : 1-back((t-cut)/(1-cut));
            if (b==EX_SNAP) {
                p.glow=mix(p.glow,130,peak);
                if (!i) p.sy=mix(p.sy,124,peak);
            } else {
                p.sx=mix(t<cut ? l.sx : r.sx,124,peak);
                p.sy=mix(t<cut ? l.sy : r.sy,124,peak);
                p.glow=mix(l.glow,r.glow,cubic(t/cut));
            }
            break;
        }
        case T6: {
            float droop=bump(t,.34f,.34f);
            p.top+=12*droop; p.lite-=8*droop; p.y+=2*droop;
            p.bottom=mix(l.bottom,r.bottom,sine((t-.18f)/.82f));
            if (r.shape==Line && l.shape!=Line) {
                p.sy=t<cut ? mix(l.sy,18,sine(t/cut))+9*bump(t,.18f,.18f)
                           : mix(80,r.sy,sine((t-cut)/(1-cut)));
            }
            break;
        }
        case T7:
            p.glow=mix(l.glow,r.glow,cubic(t/.3f));
            p.y=mix(p.y,6,bump(t,cut,.4f));
            if (t<cut) p.top+=30*sine(t/cut);
            else p.lite=r.lite;
            p.sy*=1-.32f*bump(t,cut,.32f);
            break;
        case T8: {
            float kick=t<.5f ? expo(t*2) : 1-cubic((t-.5f)*2);
            p.x+=(b==EX_PANIC ? 5 : b==EX_SHAKE ? 8 : 7)*kick;
            if (a==EX_DEAD) {
                p.glow=mix(l.glow,r.glow,cubic(t/.3f));
                p.rot+=18*sinf(pi*t);
            }
            break;
        }
        case T9:
            if (i && b==EX_WINK) {
                p.sy=t<cut ? mix(l.sy,20,sine(t/cut)) : mix(85,r.sy,back((t-cut)/(1-cut)));
            } else if (l.shape!=r.shape) p.sy*=1-.68f*bump(t,cut,.25f);
            break;
        case T10: {
            float first=bump(t,.4f,.22f);
            if (b==EX_LOVE) {
                
                float swell=1+.12f*first+.06f*sine((t-.67f)/.33f);
                p.sx=mix(l.sx,r.sx/1.06f,cubic(t/.4f))*swell;
                p.sy=mix(l.sy,r.sy/1.06f,cubic(t/.4f))*swell;
            } else scale(p,1+.12f*first+.06f*bump(t,.86f,.14f));
            p.sy=mix(p.sy,86,bump(t,.17f,.17f));
            break;
        }
        }
        if (b==EX_NEUTRAL) {
            if (groups[a]==E) scale(p,1-.06f*bump(t,.28f,.28f));
            if (groups[a]==F) p.lite=mix(l.lite,r.lite,cubic(t/.32f));
            if ((groups[a]==C || groups[a]==D) && tr.path!=T4 && tr.path!=T3)
                p.sy*=1-.72f*bump(t,.5f,35.f/tr.duration);
        }
        p.sy=std::max(7.f,p.sy);
        p.sx=std::max(15.f,p.sx);
    }
    return out;
}

void Player::change(Expr e,uint32_t now) {
    if (e>=EX_COUNT || e==target) return;
    first=current;
    source=target;
    target=e;
    started=now;
    tr=route(source,target);
}

Frame Player::sample(uint32_t now) {
    if (!moving(now)) current=hold(target,age(now));
    else current=blend(first,hold(target,0),source,target,tr,float(now-started)/tr.duration);
    return current;
}
} 

Expr expression_named(const char *name) {
    if (!name) return EX_COUNT;
    for (int n=0;n<EX_COUNT;n++)
        if (strcmp(name,motion::spec(Expr(n)).name)==0) return Expr(n);
    if (!strcmp(name,"sleep")) return EX_SLEEPY;
    if (!strcmp(name,"listening")) return EX_LISTEN;
    if (!strcmp(name,"squint")) return EX_SUSPICIOUS;
    if (!strcmp(name,"speaking")) return EX_NEUTRAL;
    return EX_COUNT;
}

Expr tagged_expression(const char *text) {
    if (!text) return EX_COUNT;
    for (const char *s=strchr(text,'[');s;s=strchr(s+1,'[')) {
        const char *end=strchr(s+1,']');
        if (!end) break;
        char tag[16]={};
        size_t n=end-s-1;
        if (n>=sizeof(tag)) continue;
        memcpy(tag,s+1,n);
        Expr e=expression_named(tag);
        if (e!=EX_COUNT) return e;
    }
    return EX_COUNT;
}
} 
