#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace activity {



class StepDetector {
    uint32_t lastSample=0, rise=0, peakAt=0, previousPeak=0;
    float gravity=1, filtered=0, envelope=0, peak=0, period=0;
    unsigned streak=0;
    bool initialized=false, above=false;

    int candidate(uint32_t now) {
        const uint32_t elapsed=now-previousPeak;
        previousPeak=now;
        
        
        if (!streak || elapsed<270 || elapsed>1350 ||
            (streak>=2 && fabsf(elapsed-period)>std::max(100.f,period*.30f))) {
            streak=1;
            return 0;
        }
        period=streak==1 ? elapsed : period+.30f*(elapsed-period);
        if (streak>=4) return 1;
        return ++streak==4 ? 4 : 0;
    }

public:
    int sample(uint32_t ms, float x, float y, float z) {
        const float magnitude=sqrtf(x*x+y*y+z*z);
        const uint32_t dt=ms-lastSample;
        lastSample=ms;
        if (!std::isfinite(magnitude) || magnitude>2.8f) {
            *this=StepDetector{};
            return 0;
        }
        if (!initialized || dt>200) {
            *this=StepDetector{};
            initialized=true;
            lastSample=ms;
            gravity=std::clamp(magnitude,.95f,1.05f);
            return 0;
        }
        if (!dt) return 0;

        
        gravity+=(magnitude-gravity)*dt/(460.f+dt);
        filtered+=(magnitude-gravity-filtered)*dt/(38.f+dt);
        envelope=std::max(fabsf(filtered),envelope*850.f/(850.f+dt));
        const float threshold=std::clamp(.32f*envelope,.052f,.22f);
        if (!above) {
            if (filtered>threshold) {
                above=true;
                peak=filtered;
                rise=peakAt=ms;
            }
            return 0;
        }
        if (filtered>peak) {peak=filtered;peakAt=ms;}
        if (filtered>.2f*threshold) return 0;
        above=false;
        const uint32_t width=ms-rise;
        if (width<55 || width>720) {streak=0;return 0;}
        return candidate(peakAt);
    }
};
} 
