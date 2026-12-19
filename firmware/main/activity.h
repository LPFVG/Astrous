#pragma once
#include "pcf85063a.h"

namespace activity {
void init(pcf85063a_dev_t *rtc);
void sample(float ax, float ay, float az);
void tick();
int steps();
int sedentary_minutes();
bool is_busy();
}  
