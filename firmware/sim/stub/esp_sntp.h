#pragma once
#define SNTP_OPMODE_POLL 0
static inline void esp_sntp_setoperatingmode(int){}
static inline void esp_sntp_setservername(int,const char*){}
static inline void esp_sntp_init(){}
