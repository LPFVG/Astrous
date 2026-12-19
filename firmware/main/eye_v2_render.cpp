#include <initializer_list>
#include "eye_v2_render.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include "esp_heap_caps.h"

namespace eye_v2_render {
namespace {
static inline bool in_squircle(float x, float y, float hw, float hh, float n) {
  const float ax = fabsf(x) / (hw > 0.1f ? hw : 0.1f);
  const float ay = fabsf(y) / (hh > 0.1f ? hh : 0.1f);
  return powf(ax, n) + powf(ay, n) <= 1.0f;
}
static void px(uint32_t *buf, int w, int h, int x, int y, uint32_t color) {
  if (x < 0 || y < 0 || x >= w || y >= h) return;
  buf[y * w + x] = color;
}
}  

static void draw_raw(lv_obj_t *canvas, uint32_t *argb, int w, int h,
          const eye_rig_v2::PairPose &pose, float pairCx, float pairCy, float scale) {
  if (!argb || w <= 0 || h <= 0) return;
  memset(argb, 0, (size_t)w * h * 4);
  const uint32_t copper = 0xFF7D573Bu;  
  const float baseCx[2] = {pairCx - 62.5f * scale, pairCx + 62.5f * scale};
  const float lidShift[2] = {-11.0f * scale, 11.0f * scale};
  const eye_rig_v2::Pose *eyes[2] = {&pose.left, &pose.right};
  for (int i = 0; i < 2; ++i) {
    const eye_rig_v2::Pose &e = *eyes[i];
    const float cx = baseCx[i] + (pose.pairX + e.lookX) * scale;
    const float cy = pairCy + (pose.pairY + e.lookY) * scale;
    const float bw = 65.0f * scale;
    const float hgt = 55.0f * e.openness * scale;
    const float taper = 36.0f / 65.0f;
    const float lidY = cy - 25.5f * scale - 9.0f * scale + e.lidY * scale;
    const float lidHalf = 60.5f * scale;
    const float th = fmaxf(3.0f, 8.0f * scale);
    const float lcx = cx + lidShift[i];
    const float ang = e.lidAngle * 0.01745329252f;
    const float slope = tanf(ang);
    const float curve = e.lidCurve * scale;
    
    if (e.lidY < 30.0f) {
      const float topY = cy - hgt * 0.5f, botY = cy + hgt * 0.5f;
      const float br = fminf(8.0f * scale, hgt * 0.28f);
      const float botHalf = 23.0f * scale;
      const float linTrans = botHalf + (br / (hgt > 0.1f ? hgt : 0.1f)) * (32.5f * scale - botHalf);
      for (int y = (int)topY; y < (int)botY; ++y) {
        const float v = (y - topY) / (hgt > 0.1f ? hgt : 0.1f);
        float half = (32.5f * (1.0f - v)) * scale + botHalf * v;
        if ((float)y > botY - br) { const float dy = ((float)y - (botY - br)); const float q = br * br - dy * dy; if (q > 0) half = (linTrans - br) + sqrtf(q); }
        for (int x = (int)(cx - half); x <= (int)(cx + half); ++x) {
          const float dx = (float)x - lcx;
          const float u = dx / (lidHalf > 1.0f ? lidHalf : 1.0f);
          const float yc = lidY + dx * slope - curve * (1.0f - u * u);
          if ((float)y < yc + th * 0.5f + 4.0f * scale) continue;
          px(argb, w, h, x, y, copper);
        }
      }
    }
    
    for (int x = (int)(lcx - lidHalf); x <= (int)(lcx + lidHalf); ++x) {
      const float dx = (float)x - lcx;
      const float u = dx / (lidHalf > 1.0f ? lidHalf : 1.0f);
      const float yc = lidY + dx * slope - curve * (1.0f - u * u);
      for (int y = (int)(yc - th * 0.5f); y <= (int)(yc + th * 0.5f); ++y) px(argb, w, h, x, y, copper);
    }
    const float rr = th * 0.5f;
    for (float ex : {-lidHalf, lidHalf}) {
      const float ey = lidY + ex * slope;
      for (int y = (int)(ey - rr); y <= (int)(ey + rr); ++y) for (int x = (int)(lcx + ex - rr); x <= (int)(lcx + ex + rr); ++x) {
        const float qx = (float)x - (lcx + ex), qy = (float)y - ey;
        if (qx*qx + qy*qy <= rr*rr) px(argb, w, h, x, y, copper);
      }
    }
  }
}

void draw(lv_obj_t *canvas, uint32_t *argb, int w, int h,
          const eye_rig_v2::PairPose &pose, float pairCx, float pairCy, float scale) {
  if (!argb || w <= 0 || h <= 0) return;
  const bool still = fabsf(pose.left.lidY) < 0.01f && fabsf(pose.right.lidY) < 0.01f &&
                    fabsf(pose.pairX) < 0.01f && fabsf(pose.pairY) < 0.01f &&
                    fabsf(pose.left.lookX) < 0.01f && fabsf(pose.right.lookX) < 0.01f &&
                    fabsf(pose.left.lookY) < 0.01f && fabsf(pose.right.lookY) < 0.01f &&
                    fabsf(pose.left.lidAngle) < 0.01f && fabsf(pose.right.lidAngle) < 0.01f &&
                    fabsf(pose.left.lidCurve) < 0.01f && fabsf(pose.right.lidCurve) < 0.01f;
  const int SS = 1;
  const int SW = w * SS, SH = h * SS;
  static uint32_t *ssbuf = nullptr;
  if (!ssbuf) ssbuf = (uint32_t*)heap_caps_malloc((size_t)SW * SH * 4, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!ssbuf) { draw_raw(canvas, argb, w, h, pose, pairCx, pairCy, scale); if (canvas) lv_obj_invalidate(canvas); return; }
  draw_raw(nullptr, ssbuf, SW, SH, pose, pairCx * SS, pairCy * SS, scale * SS);
  for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
    uint32_t sa=0, sr=0, sg=0, sb=0;
    for (int sy=0; sy<SS; ++sy) for (int sx=0; sx<SS; ++sx) {
      uint32_t p = ssbuf[(y*SS+sy)*SW + x*SS+sx];
      sa += (p>>24)&255; sr += (p>>16)&255; sg += (p>>8)&255; sb += p&255;
    }
    uint32_t n=SS*SS;
    uint32_t aa = sa / n;
    argb[y*w+x] = aa ? ((aa<<24)|0x007D573Bu) : 0u;
  }
  if (canvas) lv_obj_invalidate(canvas);
}
}  
