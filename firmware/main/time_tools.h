#pragma once
#include "pcf85063a.h"

namespace time_tools {
void init(pcf85063a_dev_t *rtc);
void tick();
void open();
void close();
bool is_open();
bool is_busy();
void select_mode(int m);
}  
