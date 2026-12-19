#include <cstdio>
#include <cstring>
#include "eye_rig_v2.h"
#include "eye_v2_render.h"
int main(){ uint32_t buf[313*110]; char path[128]; FILE* out=fopen("/tmp/eye_frames.txt","w"); for(int c=0;c<=34;c++){ for(int k=0;k<5;k++){ float t=k/4.0f; auto pose=eye_rig_v2::evaluate((eye_rig_v2::Clip)c,t,t); eye_v2_render::draw(nullptr,buf,313,110,pose,150.5f,59.5f,1.0f); snprintf(path,sizeof(path),"/tmp/eye_%02d_%d.ppm",c,k); FILE*f=fopen(path,"wb"); fprintf(f,"P6\n313 110\n255\n"); for(int i=0;i<313*110;i++){uint32_t v=buf[i]; fputc((v>>16)&255,f); fputc((v>>8)&255,f); fputc(v&255,f);} fclose(f); fprintf(out,"%s\n",path); } fprintf(out,"CLIP %d %s\n",c,eye_rig_v2::name((eye_rig_v2::Clip)c)); } fclose(out); }
