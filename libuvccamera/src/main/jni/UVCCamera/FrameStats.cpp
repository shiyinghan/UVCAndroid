// EndoCam: lets the app tell lost frames (USB packets lost, or the phone not keeping up) from a camera
// that simply sends fewer frames, e.g. when it lengthens exposure in the dark.
#include <jni.h>
#include <atomic>

extern std::atomic<long long> gEndoGoodFrames;
extern std::atomic<long long> gEndoBrokenFrames;
extern std::atomic<long long> gEndoOverflowFrames;

extern "C" JNIEXPORT jlongArray JNICALL
Java_com_serenegiant_usb_FrameStats_counters(JNIEnv *env, jclass clazz) {
    jlongArray out = env->NewLongArray(3);
    if (out == nullptr) return nullptr;
    const jlong values[3] = {
            (jlong) gEndoGoodFrames.load(),
            (jlong) gEndoBrokenFrames.load(),
            (jlong) gEndoOverflowFrames.load(),
    };
    env->SetLongArrayRegion(out, 0, 3, values);
    return out;
}
