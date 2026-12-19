#pragma once
#include "lvgl.h"
#include "eye_rig_v2.h"
namespace eye_v2_render {

void draw(lv_obj_t *canvas, uint32_t *argb, int w, int h,
          const eye_rig_v2::PairPose &pose, float pairCx, float pairCy,
          float scale);
}
