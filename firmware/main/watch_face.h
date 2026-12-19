#pragma once
#include <lvgl.h>
namespace watchface {
void init();
void init_foreground();
void set_time(int hour, int minute, float second);
void set_second_fraction(float sec);
void to_front();
lv_obj_t *answer_layer();
void set_aod(bool on);
void set_battery(int pct);
void set_steps(int steps);
void aod_shift(int dx, int dy);
}
