#include <jni.h>
#include <algorithm>
#include <cmath>
#include "engine.h"

extern "C" JNIEXPORT jlong JNICALL
Java_com_astrous_phone_EyeView_createEngine(JNIEnv*,jclass) {
    return reinterpret_cast<jlong>(new astrous::Engine{});
}
extern "C" JNIEXPORT void JNICALL
Java_com_astrous_phone_EyeView_destroyEngine(JNIEnv*,jclass,jlong addr) {
    delete reinterpret_cast<astrous::Engine*>(addr);
}
extern "C" JNIEXPORT void JNICALL
Java_com_astrous_phone_EyeView_drawEyes(JNIEnv* env,jclass,jlong addr,jint id,jlong time,
                                        jfloat x,jfloat y,jboolean blink,jfloat volume,
                                        jfloat typing,jboolean still,jfloatArray result) {
    auto &engine=*reinterpret_cast<astrous::Engine*>(addr);
    engine.draw(eyeui::Expr(id),uint32_t(time),x,y,blink,volume,typing,still);
    for(int i=0;i<2;i++){
        const auto *data=engine.eyes[i].data;
        env->SetFloatArrayRegion(result,i*astrous::stride,int(data[0]),data);
    }
}
