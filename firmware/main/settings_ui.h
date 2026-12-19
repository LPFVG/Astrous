#pragma once
#include "lvgl.h"
namespace settings_ui {
void open();
void close();
bool is_open();
lv_obj_t *root();
void init();
int brightness();
void set_brightness(int pct);
}
