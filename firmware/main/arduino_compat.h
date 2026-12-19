#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <algorithm>
#include <esp_timer.h>
#include <esp_random.h>

static inline uint32_t millis() {
    return (uint32_t)(esp_timer_get_time() / 1000ULL);
}
static inline uint32_t micros() {
    return (uint32_t)esp_timer_get_time();
}
static inline long random(long max) {
    if (max <= 0) return 0;
    return (long)(esp_random() % (uint32_t)max);
}
static inline long random(long lo, long hi) {
    if (hi <= lo) return lo;
    return lo + (long)(esp_random() % (uint32_t)(hi - lo));
}
using std::min;
using std::max;
