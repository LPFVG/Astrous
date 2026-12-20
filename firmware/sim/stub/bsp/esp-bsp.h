#pragma once
#include "lvgl.h"
inline lv_indev_t *bsp_display_get_input_dev(){return lv_indev_get_next(nullptr);}
