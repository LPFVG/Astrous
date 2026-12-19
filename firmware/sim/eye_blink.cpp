#include <cstdio>
#include <vector>
#include "eye_rig_v2.h"
#include "eye_v2_render.h"
int main(){ uint32_t buf[313*110]; std::vector<uint32_t> frames; auto add=[&](eye_rig_v2::Clip c, float t, int n){ for(int i=0;i<n;i++){ auto pose=eye_rig_v2::evaluate(c,(float)i/(float)(n>1?n-1:1),0.0f); eye_v2_render::draw(nullptr,buf,313,110,pose,150.5f,59.5f,1.0f); for(int k=0;k<313*110;k++) frames.push_back(buf[k]); } };
  add(eye_rig_v2::Clip::Neutral,0,12); add(eye_rig_v2::Clip::Blink,0,17); add(eye_rig_v2::Clip::Neutral,0,10); add(eye_rig_v2::Clip::DoubleBlink,0,28); add(eye_rig_v2::Clip::Neutral,0,12);
  FILE* f=fopen("/tmp/blink_frames.raw","wb"); fwrite(frames.data(),4,frames.size(),f); fclose(f); printf("%zu\n",frames.size()/(313*110)); }
