#include "eye_raster.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace eyeui::raster {
using namespace motion;
namespace {
constexpr float rad=.01745329252f;
float sq(float x) { return x*x; }
float length(float x,float y) { return sqrtf(x*x+y*y); }


float stroke(float x,float y,float ax,float ay,float bx,float by) {
    float dx=bx-ax, dy=by-ay, inv=1/length(dx,dy);
    float u=(x-ax)*inv, v=(y-ay)*inv;
    float along=u*dx+v*dy;
    return std::max(fabsf(u*dy-v*dx)-4.5f,std::max(-along,along-1/inv));
}

float distanceTo(Shape shape,float x,float y) {
    float u=fabsf(x),v=fabsf(y);
    switch (shape) {
    case Squircle: {
        
        float d=sqrtf(sqrtf(sq(u*u)+sq(v*v)));
        return d-30;
    }
    case Circle: return length(u,v)-27.75f;
    case Up: case Down: {
        float h=shape==Up ? y : -y;
        return std::min(length(u,h+18.75f)-4.5f,stroke(u,h,0,-18.75f,31.5f,9));
    }
    case Line: return length(std::max(0.f,u-24.75f),v)-6.75f;
    case Cross: return stroke(u,v,-24,-24,24,24);
    case Right: case Left: {
        float h=shape==Right ? x : -x;
        return std::min(length(h-28.5f,v)-4.5f,stroke(h,v,28.5f,0,-28.5f,21));
    }
    case Bar: return length(u,std::max(0.f,v-24.75f))-5.25f;
    case Heart: {
        
        float d=length(u-12.75f,y+13)-13.5f;
        float base=std::max((u+.695f*y-20.16f)*.821f,-13-y);
        return std::min(d,std::max(base,u-23.84f));
    }
    default: return 100;
    }
}
} 

void Atlas::init() {
    for (int s=0;s<ShapeCount;s++) {
        for (int y=0;y<grid;y++) for (int x=0;x<grid;x++) {
            float d=distanceTo(Shape(s),x-grid/2,y-grid/2);
            distance[s][y*grid+x]=int8_t(std::clamp(lroundf(d*16),-127L,127L));
        }
    }
}

ProjectedEye place(const Frame &frame,int i,float gazeX,float gazeY) {
    ProjectedEye p;
    static_cast<Eye&>(p)=frame.eye[i];
    const float side=i ? 1.f : -1.f;
    constexpr float focal=300.f;
    const float yaw=std::clamp(gazeX/34.f,-1.f,1.f)*28*rad;
    const float pitch=std::clamp(gazeY/26.f,-1.f,1.f)*24*rad;
    const float cy=cosf(yaw), sy=sinf(yaw), cp=cosf(pitch), sp=sinf(pitch);
    const float cr=cosf(frame.roll*rad), sr=sinf(frame.roll*rad);
    
    
    const float x=side*46.5f;
    const float depth=1/(1+x*sy/focal);
    const float offset=x*cy*depth;
    p.x+=205+gazeX+offset*cr;
    p.y+=328+gazeY+offset*sr;
    const float a=cy*depth*depth, b=-(sy+x/focal)*sp*depth*depth, d=cp*depth;
    p.xx=cr*a; p.xy=cr*b-sr*d;
    p.yx=sr*a; p.yy=sr*b+cr*d;
    const float inv=1/(a*d);
    p.kx=(sy*p.yy-cy*sp*p.yx)*depth*inv/focal;
    p.ky=(cy*sp*p.xx-sy*p.xy)*depth*inv/focal;
    if (p.top>0) p.tilt-=p.rot;
    p.tilt*=-side;
    p.rot*=-side;
    return p;
}

void Atlas::draw(uint32_t *pixels,const ProjectedEye &p) const {
    const auto *map=distance[p.shape];
    const float c=cosf(p.rot*rad),s=sinf(p.rot*rad);
    const float sx=p.sx*.01f,sy=p.sy*.01f;
    
    
    const float a=(p.xx*c+p.xy*s)*sx, b=(p.xy*c-p.xx*s)*sy;
    const float e=(p.yx*c+p.yy*s)*sx, d=(p.yy*c-p.yx*s)*sy;
    const float inv=256/(a*d-b*e);
    const int ux=lroundf(d*inv),uy=lroundf(-b*inv);
    const int vx=lroundf(-e*inv),vy=lroundf(a*inv);
    const int kx=lroundf(p.kx*65536),ky=lroundf(p.ky*65536);
    const float subX=.5f-(p.x-roundf(p.x)),subY=.5f-(p.y-roundf(p.y));
    const int u0=lroundf(ux*subX+uy*subY),v0=lroundf(vx*subX+vy*subY);
    const bool lids=p.shape==Squircle || p.shape==Circle;
    const bool curved=p.shape==Line && fabsf(p.bend)>.1f;
    const int top=lroundf((p.top*.75f-37.5f)*256);
    
    const float base=37.5f-p.bottom*.75f+std::min(0.f,p.lowerBend)*1.55f;
    const int bottom=lroundf(base*256);
    const int slope=lroundf(256*tanf(p.tilt*rad));
    const int bend=lroundf(p.bend*256), lower=lroundf(p.lowerBend*256);
    const uint32_t ink=(lroundf(.31f*p.lite)<<16)|(lroundf(.42f*p.lite)<<8)|lroundf(.68f*p.lite);
    
    uint8_t alpha[256];
    for (int i=0;i<256;i++) {
        float d=(i-128)*.0625f;
        float core=std::clamp(.5f-d*std::max(.35f,std::min(sx,sy)),0.f,1.f);
        float halo=sq(std::min(1.f,(8-d)/8))*.14f*p.glow;
        alpha[i]=uint8_t(core*255+(1-core)*halo+.5f);
    }
    memset(pixels,0,size*size*sizeof(*pixels));
    const int rx=std::min(size/2,int(45*(fabsf(a)+fabsf(b))+2));
    const int ry=std::min(size/2,int(45*(fabsf(e)+fabsf(d))+2));
    for (int y=-ry;y<ry;y++) {
        int lu=-rx*ux+y*uy+u0;
        int lv=-rx*vx+y*vy+v0;
        int k=-rx*kx+y*ky+(kx+ky)/2;
        auto *row=pixels+(y+size/2)*size+size/2;
        for (int x=-rx;x<rx;x++,lu+=ux,lv+=vx,k+=kx) {
            if (abs(lu)>14000 || abs(lv)>14000) continue;
            
            
            int kk=(k*k)>>16;
            int correction=k+kk+((kk*k)>>16);
            int u=lu+((lu*correction)>>16), v=lv+((lv*correction)>>16);
            int a=u+(grid/2)*256, b=v+(grid/2)*256;
            if (unsigned(a)>=(grid-1)*256u) continue;
            int lid=-128;
            if (lids || curved) {
                
                int arc=std::max(0,256-((u*u)>>18));
                if (curved) b+=(bend*arc)>>9;
                else {
                    int upper=top+((slope*u+bend*arc)>>8);
                    int lowerEdge=bottom-((lower*arc)>>8);
                    lid=std::max(upper-v,v-lowerEdge)>>4;
                    if (lid>=127) continue;
                }
            }
            if (unsigned(b)>=(grid-1)*256u) continue;
            const int8_t *m=map+(b>>8)*grid+(a>>8);
            int f=a&255,g=b&255;
            int d0=m[0]*(256-f)+m[1]*f;
            int d1=m[grid]*(256-f)+m[grid+1]*f;
            int d=(d0*(256-g)+d1*g+32768)>>16;
            int opacity=alpha[128+std::max(d,lid)];
            if (opacity) row[x]=ink|(uint32_t(opacity)<<24);
        }
    }
}
} 
