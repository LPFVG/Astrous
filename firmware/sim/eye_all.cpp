#include <cstdio>
#include <vector>
#include <string.h>
#include "eye_rig_v2.h"
#include "eye_v2_render.h"
static void lp(const eye_rig_v2::Pose&a,const eye_rig_v2::Pose&b,float k,eye_rig_v2::Pose&o){const float*pa=(const float*)&a,*pb=(const float*)&b;float*po=(float*)&o;for(size_t i=0;i<sizeof(eye_rig_v2::Pose)/4;i++)po[i]=pa[i]+(pb[i]-pa[i])*k;}
static void lpair(const eye_rig_v2::PairPose&a,const eye_rig_v2::PairPose&b,float k,eye_rig_v2::PairPose&o){lp(a.left,b.left,k,o.left);lp(a.right,b.right,k,o.right);o.pairX=a.pairX+(b.pairX-a.pairX)*k;o.pairY=a.pairY+(b.pairY-a.pairY)*k;o.pairScale=a.pairScale+(b.pairScale-a.pairScale)*k;o.pairRot=a.pairRot+(b.pairRot-a.pairRot)*k;o.eyeGap=a.eyeGap+(b.eyeGap-a.eyeGap)*k;}
int main(){ uint32_t buf[313*110]; std::vector<uint32_t> out; FILE* meta=fopen("/tmp/eye_all_meta.txt","w"); int N=16,T=6; eye_rig_v2::PairPose prev=eye_rig_v2::neutral(); bool have=false; for(int c=0;c<=34;c++){ auto clip=(eye_rig_v2::Clip)c; for(int i=0;i<N;i++){ float t=(float)i/(float)(N-1); auto pose=eye_rig_v2::evaluate(clip,t,0.0f); if(have && i<T){ float k=(float)i/(float)T; k=k*k*(3-2*k); lpair(prev,pose,k,pose); } eye_v2_render::draw(nullptr,buf,313,110,pose,150.5f,59.5f,1.0f); for(int k=0;k<313*110;k++) out.push_back(buf[k]); } auto end=eye_rig_v2::evaluate(clip,1.0f,0.0f); prev=end; have=true; fprintf(meta,"%d %s\n",c,eye_rig_v2::name(clip)); } fclose(meta); FILE* f=fopen("/tmp/eye_all.raw","wb"); fwrite(out.data(),4,out.size(),f); fclose(f); printf("%zu\n",out.size()/(313*110)); }
