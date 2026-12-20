#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace anima_ui {


using Correlation=std::array<uint8_t,9>;
inline Correlation correlate(const int16_t *pcm,int frames) {
    Correlation out{};
    if(!pcm||frames<64)return out;
    
    for(int lag=-4;lag<=4;++lag){
        float ab=0,aa=0,bb=0;
        for(int i=5;i<frames-4;++i){
            int a=4*i,b=4*(i+lag)+2;
            float x=pcm[a]-pcm[a-4],y=pcm[b]-pcm[b-4];
            ab+=x*y;aa+=x*x;bb+=y*y;
        }
        if(aa>0&&bb>0) out[lag+4]=uint8_t(std::clamp(128.f+127.f*ab/sqrtf(aa*bb),1.f,255.f));
    }
    return out;
}


struct StereoReflex {
    float floor[2]{};
    int previous[2]{}, pending=0, lastMask=0;
    bool primed=false;

    static int leadingSide(const Correlation &c) {
        const int k=int(std::max_element(c.begin(),c.end())-c.begin());
        if(k==0 || k==8 || c[k]<195)return 0;
        for(int i=0;i<9;++i)
            if(std::abs(i-k)>1 && c[k]-c[i]<12)return 0;
        const int curve=2*c[k]-c[k-1]-c[k+1];
        if(curve<6)return 0;
        float lag=k-4+.5f*(c[k+1]-c[k-1])/curve;
        if(fabsf(lag)<.45f || fabsf(lag)>3.1f)return 0;
        return lag>0?-1:1;
    }
    int update(int a,int b,const Correlation &c) {
        int mask=0;
        for(int i=0;i<2;++i){
            const int v=i?b:a;
            if(!primed)floor[i]=std::max(2,v);
            if(v>std::max(10.f,3.6f*floor[i]) && v>2*previous[i]+3) mask|=1<<i;
            else floor[i]+=.08f*(v-floor[i]);
            previous[i]=v;
        }
        primed=true;
        
        int result=pending;
        if((result<0 && (mask&2)) || (result>0 && (mask&1)))result=0;
        pending=0;
        const int high=std::max(a,b), low=std::min(a,b);
        if((mask==1 || mask==2) && (lastMask|mask)!=3 && high<255 &&
           high>=low+4 && high*4>=low*5 && ((mask==1)==(a>b))){
            const int side=mask==1?-1:1;
            if(low<4 || leadingSide(c)!=-side)pending=side*std::min(24,13+(high-low)/5);
        }
        lastMask=mask;
        return result;
    }
};

inline void pack(const uint8_t (&in)[30],char (&out)[41]){
    constexpr char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for(int i=0,j=0;i<30;i+=3){
        const uint32_t v=(uint32_t(in[i])<<16)|(uint32_t(in[i+1])<<8)|in[i+2];
        for(int shift=18;shift>=0;shift-=6)out[j++]=alphabet[(v>>shift)&63];
    }
    out[40]=0;
}
}
