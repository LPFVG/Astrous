#pragma once
#include <stdint.h>
namespace v52_face {
void init();
void tick(uint32_t ms);
void set_time(const char *hhmm);
void set_battery(int percent);
void set_second(int sec);
void set_expression(const char *reply);
void look_at(int x, int y);
void look_at_imu(float roll, float pitch);
void set_subtitle(const char *text);
void set_status(const char *text);
void pause(bool on);
void set_aod(bool on);
}
