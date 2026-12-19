#pragma once
#include "eye_motion.h"

namespace eyeui::raster {

constexpr int size = 120;
constexpr int grid = 90;
struct ProjectedEye : motion::Eye {
    
    
    float xx=1, xy=0, yx=0, yy=1, kx=0, ky=0;
};
struct Atlas {
    int8_t distance[motion::ShapeCount][grid*grid];
    void init();
    void draw(uint32_t *pixels, const ProjectedEye &p) const;
};

ProjectedEye place(const motion::Frame &frame,int side,float gazeX=0,float gazeY=0);
} 
