#include <initializer_list>
#include "eye_rig_v2.h"
#include <math.h>

namespace eye_rig_v2 {
namespace {
float cl(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
float sstep(float t) { t = cl(t, 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }
Pose both(const PairPose& p) { return p.left; }
void setBoth(PairPose& p, float openness, float lidY, float lidAngle ,
             float lookX, float lookY, float persp) {
  for (Pose* e : {&p.left, &p.right}) {
    e->openness = openness; e->lidY = lidY; e->lidAngle = lidAngle;
    e->lookX = lookX; e->lookY = lookY; e->persp = persp;
  }
}
void copyEye(const Pose& src, Pose& dst) { dst = src; }
}  

PairPose neutral() { return PairPose{}; }
const char* name(Clip c) {
  static const char* n[] = {"neutral","blink","double_blink","slow_blink","look_up","look_down","look_left","look_right","happy","sad","angry","surprised","scared","sleepy","bored","confused","thinking","listening","speaking","wink","love","dizzy","dead","curious","suspicious","excited","shake","snap","look_center","saccade","squint","look_up_left","look_up_right","look_down_left","look_down_right"};
  return n[(int)c];
}
uint16_t duration_ms(Clip c) {
  switch (c) {
    case Clip::Blink: return 520; case Clip::DoubleBlink: return 900;
    case Clip::SlowBlink: return 1100; case Clip::Surprised: return 600;
    case Clip::Sad: return 900; case Clip::Sleepy: return 1400;
    case Clip::Love: return 1100; case Clip::Dizzy: return 1600;
    case Clip::Suspicious: return 2200; case Clip::Shake: return 500;
    default: return 700;
  }
}
PairPose evaluate(Clip c, float t, float seconds) {
  PairPose p = neutral();
  t = cl(t, 0.0f, 1.0f);
  const float k = sstep(t);
  switch (c) {
    case Clip::Blink: {
      
      float q = t < 0.28f ? t / 0.28f : (t < 0.38f ? 1.0f : (1.0f - (t - 0.38f) / 0.62f));
      q = sstep(q);
      setBoth(p, 1.0f - 0.40f * q, 36.0f * q, 0.0f, 0.0f, 0.0f, 0.0f);
      break;
    }
    case Clip::DoubleBlink: {
      float q;
      if (t < 0.16f) q = t / 0.16f;
      else if (t < 0.24f) q = 1.0f;
      else if (t < 0.36f) q = 1.0f - 0.80f * sstep((t - 0.24f) / 0.12f);
      else if (t < 0.46f) q = 0.20f + 0.80f * sstep((t - 0.36f) / 0.10f);
      else if (t < 0.54f) q = 1.0f;
      else q = 1.0f - sstep((t - 0.54f) / 0.46f);
      q = sstep(q); setBoth(p, 1.0f - 0.40f * q, 36.0f * q, 0.0f, 0.0f, 0.0f, 0.0f); break;
    }
    case Clip::SlowBlink: {
      float q = t < 0.42f ? t / 0.42f : (t < 0.55f ? 1.0f : 1.0f - (t - 0.55f) / 0.45f);
      q = sstep(q); setBoth(p, 1.0f - 0.35f * q, 30.0f * q, 0.0f, 0.0f, 0.0f, 0.0f); break;
    }
    case Clip::LookUp: setBoth(p,1,0,0,0,-12,0); break;
    case Clip::LookDown: setBoth(p,0.85f,0,0,0,10,0); break;
    case Clip::LookLeft: setBoth(p,1,0,0,-18,0,-1); break;
    case Clip::LookRight: setBoth(p,1,0,0,18,0,1); break;
    case Clip::Happy: setBoth(p,0.62f,0,0,0,0,0); p.left.lidCurve = p.right.lidCurve = 8.0f; break;
    case Clip::Sad: setBoth(p,0.78f,4,0,0,6,0); p.left.lidAngle = -14; p.right.lidAngle = 14; break;
    case Clip::Angry: setBoth(p,0.72f,6,0,0,0,0); p.left.lidAngle = 18; p.right.lidAngle = -18; break;
    case Clip::Surprised: setBoth(p,1.12f,-10,0,0,0,0); p.left.seam = p.right.seam = 8; p.left.taper = p.right.taper = 0.9f; break;
    case Clip::Scared: setBoth(p,1.12f,-10,0,0,0,0); p.left.seam = p.right.seam = 8; p.left.lidAngle = -6; p.right.lidAngle = 6; break;
    case Clip::Sleepy: setBoth(p,0.65f,18,0,0,0,0); p.left.lidAngle = -4; p.right.lidAngle = 4; break;
    case Clip::Bored: setBoth(p,0.78f,14,0,12,0,0.65f); break;
    case Clip::Confused: p.pairRot = 5; p.left.lidAngle = 10; p.right.lidAngle = -8; p.right.lidY = -4; p.left.openness=0.95f; p.right.openness=0.85f; break;
    case Clip::Thinking: setBoth(p,1,0,0,14,-10,0.75f); p.right.lidY = -4; break;
    case Clip::Listening: setBoth(p,1.12f,0,0,0,-7,0); p.pairRot = 7; break;
    case Clip::Speaking: { float q=0.5f+0.5f*sinf(t*6.283f*4.0f); setBoth(p,0.82f+0.24f*q,0,0,0,0,0); p.pairY=2.0f*q; break; }
    case Clip::Wink: p.left.openness = 0.6f; p.left.lidY = 36; p.right.openness = 0.9f; p.right.lidY = 2; break;
    case Clip::Love: setBoth(p,0.60f,0,0,0,0,0); p.left.lidCurve = p.right.lidCurve = 11; p.pairScale = 1.06f; p.pairY = -2.0f * sinf(t * 6.283f * 2.0f); break;
    case Clip::Dizzy: setBoth(p,0.85f,0,0,0,0,0); p.pairRot=4; p.left.lookX=-10; p.right.lookX=10; p.left.lookY=5; p.right.lookY=-5; p.left.lidAngle=8; p.right.lidAngle=-8; p.left.openness=0.65f; p.right.openness=1.0f; p.left.lidY=4; p.right.lidY=-3; break;
    case Clip::Dead: setBoth(p,0.6f,44,0,0,5,0); p.left.lidAngle = 0; p.right.lidAngle = 0; p.pairY = 6.0f; break;
    case Clip::Curious: p.pairRot = 6; setBoth(p,1,0,0,10,-4,0.55f); p.right.lidY = -6; p.right.openness = 1.1f; break;
    case Clip::Suspicious: setBoth(p,0.7f,12,6,0,0,0); p.left.lidAngle = 0; p.right.lidAngle = 6; p.left.lookX = p.right.lookX = (t < 0.5f ? -14 : 14); break;
    case Clip::Excited: setBoth(p,1.12f,-10,0,0,0,0); p.left.lidCurve = p.right.lidCurve = 2.5f; p.pairY = sinf(t * 6.283f * 2.0f) * 4.0f; break;
    case Clip::Shake: p.pairX = sinf(t * 6.283f * 3.0f) * 16.0f * expf(-2.2f * t); p.pairY = sinf(t * 6.283f * 2.0f) * 4.0f; break;
    case Clip::Snap: { float q = t < 0.18f ? t / 0.18f : 1.0f - (t - 0.18f) / 0.82f; q = sinf(cl(q,0,1) * 3.14159f); setBoth(p,0.8f + 0.35f*q, 0, 0, 0, 0, 0); break; }
    case Clip::LookCenter: setBoth(p,1,0,0,0,0,0); break;
    case Clip::Saccade: { float q=sinf(t*6.283f*2.0f); setBoth(p,1,0,0,q*16.0f,0,0); break; }
    case Clip::Squint: setBoth(p,0.45f,10,0,0,0,0); break;
    case Clip::LookUpLeft: setBoth(p,1,0,0,-14,-10,-0.7f); break;
    case Clip::LookUpRight: setBoth(p,1,0,0,14,-10,0.7f); break;
    case Clip::LookDownLeft: setBoth(p,0.9f,0,0,-14,10,-0.7f); break;
    case Clip::LookDownRight: setBoth(p,0.9f,0,0,14,10,0.7f); break;
    default: break;
  }
  (void)k; (void)seconds; return p;
}
}  
