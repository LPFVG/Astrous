#pragma once
#include <stdint.h>
#ifdef TOOLS_SIM
#include "lvgl.h"
static inline int64_t esp_timer_get_time(){return lv_tick_get()*1000LL;}
#else
static inline int64_t esp_timer_get_time(){return 0;}
#endif
