#pragma once
#include "lvgl.h"

namespace watchface::hands {
void init(lv_obj_t *parent, int cx, int cy);
void visible(bool on);
void reading(float amount);
void set_time(int hour, int minute, float second);
void sweep(float seconds);
}
