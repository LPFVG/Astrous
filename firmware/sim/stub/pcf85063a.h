#pragma once
#include "esp_err.h"
typedef struct pcf85063a_dev_t pcf85063a_dev_t;
struct pcf85063a_datetime_t { int year,month,day,dotw,hour,min,sec; };
inline int sim_rtc_day=17;
static inline esp_err_t pcf85063a_set_time_date(pcf85063a_dev_t*,pcf85063a_datetime_t){return ESP_OK;}
static inline esp_err_t pcf85063a_get_time_date(pcf85063a_dev_t*,pcf85063a_datetime_t *d){ if(d){d->year=2026;d->month=12;d->day=sim_rtc_day;d->hour=7;d->min=0;d->sec=0;} return ESP_OK;}
