#include "receiver.hpp"
#include <aaudio/AAudio.h>
#include <jni.h>

namespace {
wt::Receiver receiver;
AAudioStream* stream=nullptr;
std::atomic<bool> deviceLost{false};
unsigned initialUnderruns=0;
aaudio_data_callback_result_t play(AAudioStream*,void*,void* output,int32_t frames) {
    receiver.audio.render(static_cast<int16_t*>(output),unsigned(frames));return AAUDIO_CALLBACK_RESULT_CONTINUE;
}
void failed(AAudioStream*,void*,aaudio_result_t){deviceLost.store(true);}
void closeOutput() {
    if(stream){AAudioStream_requestStop(stream);AAudioStream_close(stream);stream=nullptr;}
    deviceLost.store(false);
}
aaudio_result_t openOutput(){
    for(auto mode:{AAUDIO_SHARING_MODE_EXCLUSIVE,AAUDIO_SHARING_MODE_SHARED}){
        AAudioStreamBuilder* builder=nullptr;auto ret=AAudio_createStreamBuilder(&builder);if(ret!=AAUDIO_OK)return ret;
        AAudioStreamBuilder_setDirection(builder,AAUDIO_DIRECTION_OUTPUT);
        AAudioStreamBuilder_setSharingMode(builder,mode);
        AAudioStreamBuilder_setPerformanceMode(builder,AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
        AAudioStreamBuilder_setFormat(builder,AAUDIO_FORMAT_PCM_I16);
        AAudioStreamBuilder_setChannelCount(builder,2);
        AAudioStreamBuilder_setSampleRate(builder,wt::rate);
        AAudioStreamBuilder_setDataCallback(builder,play,nullptr);
        AAudioStreamBuilder_setErrorCallback(builder,failed,nullptr);
        ret=AAudioStreamBuilder_openStream(builder,&stream);AAudioStreamBuilder_delete(builder);
        if(ret==AAUDIO_OK){
            AAudioStream_setBufferSizeInFrames(stream,2*AAudioStream_getFramesPerBurst(stream));
            ret=AAudioStream_requestStart(stream);
            if(ret==AAUDIO_OK) return ret;
            closeOutput();
        }
        if(mode==AAUDIO_SHARING_MODE_SHARED)return ret;
    }
    return AAUDIO_ERROR_UNAVAILABLE;
}
std::string readText(JNIEnv* env,jstring s) {
    if(!s)return {};const char* p=env->GetStringUTFChars(s,nullptr);
    if(!p)return {};std::string value(p);env->ReleaseStringUTFChars(s,p);return value;
}
}
extern "C" JNIEXPORT jstring JNICALL Java_io_wiretone_app_SpeakerService_begin(JNIEnv* env,jclass,jboolean wifi,jstring h,jstring k){
    receiver.stop();closeOutput();auto result=openOutput();
    if(result!=AAUDIO_OK)return env->NewStringUTF(AAudio_convertResultToText(result));
    initialUnderruns=receiver.audio.underruns();
    receiver.start(wifi,readText(env,h),readText(env,k));return nullptr;
}
extern "C" JNIEXPORT void JNICALL Java_io_wiretone_app_SpeakerService_end(JNIEnv*,jclass){receiver.stop();closeOutput();}
extern "C" JNIEXPORT jstring JNICALL Java_io_wiretone_app_SpeakerService_snapshot(JNIEnv* env,jclass){
    if(deviceLost.exchange(false)){closeOutput();if(openOutput()!=AAUDIO_OK){deviceLost=true;return env->NewStringUTF("正在重新打开音频设备");}}
    return env->NewStringUTF(receiver.status().c_str());
}
extern "C" JNIEXPORT void JNICALL Java_io_wiretone_app_SpeakerService_readMetrics(JNIEnv* env,jclass,jintArray out){
    jint values[]={jint(receiver.audio.depthMs()),stream?AAudioStream_getFramesPerBurst(stream):0,
                   jint(receiver.audio.underruns()-initialUnderruns)};
    env->SetIntArrayRegion(out,0,3,values);
}
