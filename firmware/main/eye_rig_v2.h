#pragma once
#include <stdint.h>




namespace eye_rig_v2 {

struct Pose {
  float lidLen = 132.0f;
  float overhangOut = 44.0f, overhangIn = 16.0f;
  float lidThick = 8.0f, lidY = 0.0f, lidAngle = 0.0f, lidCurve = 0.0f;
  float seam = 4.0f, bodyW = 72.0f, bodyH = 60.0f, taper = 0.70f;
  float cornerR = 8.0f, openness = 1.0f;
  float lookX = 0.0f, lookY = 0.0f, persp = 0.0f, squash = 1.0f;
};

struct PairPose {
  Pose left, right;
  float pairX = 0.0f, pairY = 0.0f, pairScale = 1.0f, pairRot = 0.0f, eyeGap = 0.0f;
};

enum class Clip : uint8_t {
  Neutral, Blink, DoubleBlink, SlowBlink, LookUp, LookDown, LookLeft, LookRight,
  Happy, Sad, Angry, Surprised, Scared, Sleepy, Bored, Confused, Thinking,
  Listening, Speaking, Wink, Love, Dizzy, Dead, Curious, Suspicious, Excited,
  Shake, Snap,
  LookCenter, Saccade, Squint, LookUpLeft, LookUpRight, LookDownLeft, LookDownRight,
};

PairPose neutral();


PairPose evaluate(Clip clip, float t, float seconds);
const char* name(Clip clip);
uint16_t duration_ms(Clip clip);

}  
