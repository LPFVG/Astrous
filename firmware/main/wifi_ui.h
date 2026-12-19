#pragma once

#include "pcf85063a.h"

namespace wifi_ui {
void init(pcf85063a_dev_t *rtc,bool start=true);
void open();
void close();
bool is_open();
bool is_enabled();
bool connected();
void set_enabled(bool on);
void release_driver();
bool restore_driver();
bool proximity_scan();
bool proximity_done();
int proximity_count();
void proximity_ap(int i, char *ssid, int n, int *rssi);
}
