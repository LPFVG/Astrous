
#include "eye_raster.h"
#include <cmath>
#include <initializer_list>
#include <cstdio>
#include <cstdlib>
#include <cstring>
using namespace eyeui;
using namespace eyeui::motion;

static raster::Atlas atlas;
static uint32_t tile[raster::size*raster::size];
static constexpr int W=240,H=132;
static uint32_t frame[W*H];

static void require(bool condition) {
    if (!condition) { fprintf(stderr,"Eye regression failed\n"); std::abort(); }
}

static void draw(const Frame &f) {
    std::memset(frame,0,sizeof(frame));
    for (int i=0;i<2;i++) {
        auto p=raster::place(f,i);
        require(p.shape<ShapeCount && p.sy>0 && p.sx>0 && std::isfinite(p.rot));
        atlas.draw(tile,p);
        int x0=lroundf(p.x)-205+W/2-raster::size/2;
        int y0=lroundf(p.y)-328+H/2-raster::size/2;
        for (int y=0;y<raster::size;y++) for (int x=0;x<raster::size;x++) {
            auto v=tile[y*raster::size+x];
            if (unsigned(x+x0)<W && unsigned(y+y0)<H && v)
                frame[(y+y0)*W+x0+x]=v;
        }
    }
}

static void projection_test() {
    Frame flat=hold(EX_NEUTRAL,0);
    const auto l=raster::place(flat,0),r=raster::place(flat,1);
    require(r.x-l.x==93 && l.xx==1 && l.yy==1 && l.kx==0);
    for (int x=1;x<=34;x++) {
        auto near=raster::place(flat,0,x,0),far=raster::place(flat,1,x,0);
        auto mirror=raster::place(flat,1,-x,0);
        require(near.xx>far.xx && near.yy>far.yy && far.x-near.x<93);
        require(fabsf(near.x+mirror.x-410)<.001f && near.xx==mirror.xx);
        require(near.kx>0 && mirror.kx<0);
    }
    auto pitch=raster::place(flat,0,0,26);
    require(pitch.yy<1 && pitch.xx==1 && pitch.ky>0);
    for (int expr=0;expr<EX_COUNT;expr++) for (int side=0;side<2;side++) {
        for (int x:{-34,0,34}) for (int y:{-26,0,26}) for (int direction:{-1,1}) {
            auto p=raster::place(hold(Expr(expr),260),side,x,y);
            p.sx*=direction>0 ? 1.21f : .86f;
            p.sy*=direction>0 ? .84f : 1.20f;
            atlas.draw(tile,p);
            const int n=raster::size;
            for (int i=0;i<n;i++) {
                if ((tile[i]|tile[n*(n-1)+i]|tile[i*n]|tile[i*n+n-1])>>28) {
                    fprintf(stderr,"Clipped eye %d, side %d, gaze %d,%d, stretch %d\n",expr,side,x,y,direction);
                    require(false);
                }
            }
        }
    }
    puts("Perspective, symmetry and extreme-pose margins passed.");
}

static void test() {
    projection_test();
    struct Check { int a,b,t,ms; };
    const Check key[]={{0,1,2,140},{1,16,2,100},{3,23,7,180},{4,25,8,95},
        {20,27,9,140},{13,12,8,160},{0,10,10,180},{0,11,9,110},{0,4,5,90},
        {2,24,4,260},{16,13,7,130},{29,18,8,90},{18,19,5,90},{28,3,3,220},{26,6,6,300}};
    for (const auto &k:key) {
        auto tr=route(Expr(k.a),Expr(k.b));
        require(tr.path==k.t && tr.duration==k.ms);
    }
    unsigned seen=0;
    for (int i=0;i<EX_COUNT;i++) {
        Expr a=Expr(i);
        require(expression_named(spec(a).name)==a);
        for (int j=0;j<EX_COUNT;j++) {
            Expr b=Expr(j);
            Transition tr=route(a,b);
            require(tr.duration>=90 && tr.path>=T1 && tr.path<=T10);
            seen|=1u<<tr.path;
            for (int n=0;n<=16;n++) {
                auto p=blend(hold(a,900),hold(b,0),a,b,tr,n/16.f);
                if (n==0 || n==16) for (int k=0;k<2;k++)
                    require(p.eye[k].shape==spec(n==0 ? a : b).pose.eye[k].shape);
                draw(p);
            }
        }
    }
    require(seen==2046 && tagged_expression("[ok] [pleading]")==EX_PLEADING);
    Player player;
    player.change(EX_LOVE,0xfffffff0u);
    auto old=player.sample(78);
    player.change(EX_PANIC,78);
    auto p=player.sample(78);
    require(old.eye[0].shape==p.eye[0].shape && old.eye[0].sy==p.eye[0].sy);
    require(!player.moving(200) && blink(63,150)<.1f && blink(150,150)==1);
    puts("30 expressions, 900 routes, 15 key pairs, 10 path types, interruption and timer wrap passed.");
}

int main(int argc,char **argv) {
    atlas.init();
    if (argc==1) { test(); return 0; }
    if (!strcmp(argv[1],"--timings")) {
        for (int a=0;a<EX_COUNT;a++) for (int b=0;b<EX_COUNT;b++)
            printf("%d %d %u\n",a,b,a==b ? 0u : unsigned(route(Expr(a),Expr(b)).duration));
        return 0;
    }
    if (!strcmp(argv[1],"--names")) {
        for (int i=0;i<EX_COUNT;i++) puts(spec(Expr(i)).name);
        return 0;
    }
    
    int a,b,ms,age;
    while (scanf("%d%d%d%d",&a,&b,&ms,&age)==4) {
        bool manual=b==EX_COUNT;
        Expr src=Expr(a%EX_COUNT),dst=Expr(b%EX_COUNT);
        auto tr=route(src,dst);
        Frame f;
        if (ms<0) f=hold(dst,age);
        else if (ms<tr.duration && src!=dst)
            f=blend(hold(src,age),hold(dst,0),src,dst,tr,float(ms)/tr.duration);
        else {
            unsigned t=ms-(src==dst ? 0 : tr.duration);
            f=hold(dst,t);
            for (Eye &p : f.eye) {
                if (manual) p.sy*=blink(t-500u,150);
                if (dst==EX_THINKING) p.sy*=blink(t,120)*blink(t-175u,120);
                if (dst==EX_LISTEN) p.sy+=14*fabsf(sinf(t*.014f))*sinf(t*.002f)*sinf(t*.002f);
            }
        }
        draw(f);
        fwrite(frame,sizeof(frame),1,stdout);
    }
}
