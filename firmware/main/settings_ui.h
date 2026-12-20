#pragma once
#include "lvgl.h"
namespace settings_ui {
void open();
void close();
bool is_open();
lv_obj_t *root();
void init();
void on_mode(bool (*send)(int));
void sync_mode(int mode,int seconds=0);
int mode();
int brightness();
bool sound_reaction();
void set_brightness(int pct);
}
