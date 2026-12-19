#include "step_detector.h"
#include <cstdio>
#include <cstdlib>

#define CHECK(test) do { if (!(test)) {fprintf(stderr,"FAILED line %d: %s\n",__LINE__,#test); exit(1);} } while (0)



static int replay(int cadence,float amplitude,int interval,bool pulse=false,uint32_t start=0) {
    activity::StepDetector d;
    int total=0;
    for (int t=-2000; t<61000;) {
        const double cycles=double(t)*cadence/60000.;
        const double wave=pulse ? (fmod(cycles,1.)<.4 ? 1 : 0) : sin(cycles*6.283185307);
        float g=1+(t>=0 && t<60000 ? amplitude*wave : 0.f);
        total+=d.sample(start+uint32_t(t+2000),0,0,g);
        
        t+=interval ? interval : (t<10000 ? 33 : 48)+(t%7)-3;
    }
    return total;
}

int main() {
    for (int rate : {60,75,90,100,110,120,130,140,160,180}) {
        for (int dt : {33,40,48,50,66,0}) {
            const int n=replay(rate,.5f,dt);
            if (dt==33 || dt==48 || !dt)
                printf("%d/min at %d ms (0=mixed): %d\n",rate,dt,n);
            CHECK(abs(n-rate)<=1);
        }
        for (int dt : {33,48}) {
            CHECK(abs(replay(rate,.1f,dt)-rate)<=1);
            CHECK(abs(replay(rate,.8f,dt)-rate)<=1);
            CHECK(abs(replay(rate,.4f,dt,true)-rate)<=1);
        }
    }
    CHECK(replay(90,.5f,33,false,UINT32_MAX-7000)==90);
    for (int dt : {33,48}) {
        CHECK(replay(90,0,dt)==0);
        CHECK(replay(90,.04f,dt)==0);
        for (int rate=240;rate<=600;rate+=5) CHECK(replay(rate,.6f,dt)==0);
    }
    activity::StepDetector d;
    unsigned t=0;
    auto cycle=[&](float a) {
        int count=0;
        for(int i=0;i<20;++i)
            count+=d.sample(t+=33,0,0,1+(i<6 ? a : 0));
        return count;
    };
    CHECK(!cycle(0));
    CHECK(!cycle(.5f)); 
    CHECK(!cycle(0) && !cycle(0));
    CHECK(!cycle(.5f) && !cycle(.5f) && !cycle(.5f));
    t+=300; 
    CHECK(!cycle(0));
    CHECK(!cycle(.5f) && !cycle(.5f) && !cycle(.5f));
    CHECK(cycle(.5f)==4 && cycle(.5f)==1);
    CHECK(!cycle(3.f));
    CHECK(!d.sample(t+=33,NAN,0,1));
    CHECK(!cycle(0) && !cycle(.5f));
    puts("Step detector checks passed");
}
