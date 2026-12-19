#pragma once
typedef void (*TaskFunction_t)(void*);
static inline void xTaskCreate(TaskFunction_t,const char*,int,void*,int,void**){}
static inline void vTaskDelay(int){}
static inline void vTaskDelete(void*){}
