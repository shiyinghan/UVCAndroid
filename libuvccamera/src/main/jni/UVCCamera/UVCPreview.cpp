/*
 * UVCCamera
 * library and sample to access to UVC web camera on non-rooted Android device
 *
 * Copyright (c) 2014-2017 saki t_saki@serenegiant.com
 *
 * File name: UVCPreview.cpp
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 *  You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 *  Unless required by applicable law or agreed to in writing, software
 *  distributed under the License is distributed on an "AS IS" BASIS,
 *  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *  See the License for the specific language governing permissions and
 *  limitations under the License.
 *
 * All files in the folder are under this Apache License, Version 2.0.
 * Files in the jni/libjpeg, jni/libusb, jin/libuvc, jni/rapidjson folder may have a different license, see the respective files.
*/

#include <stdlib.h>
#include <linux/time.h>
#include <unistd.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <sys/resource.h>

#ifndef LOG_NDEBUG
#define  LOCAL_DEBUG 1
#endif

#include "utilbase.h"
#include "UVCPreview.h"
#include "libuvc_internal.h"

#define MAX_FRAME 4
// RGBA_8888/RGBX_8888:4
// RGB_565:2
#define PREVIEW_PIXEL_BYTES 4
#define FRAME_POOL_SZ MAX_FRAME + 2

/**
 * best effort hints for the streaming threads: a higher priority and, on
 * big.LITTLE SoCs, only the CPU cluster with the highest max frequency.
 * both calls are allowed to fail, streaming keeps working either way.
 */
static void boostStreamingThread() {
    if (setpriority(PRIO_PROCESS, 0, -8) < 0) {
        LOGV("setpriority failed: %s", strerror(errno));
    }

    const int ncpu = (int) sysconf(_SC_NPROCESSORS_ONLN);
    if (ncpu < 2 || ncpu > 64) {
        return;
    }
    long max_freq[64];
    long top_freq = 0;
    for (int i = 0; i < ncpu; i++) {
        char path[128];
        snprintf(path, sizeof(path),
                 "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", i);
        FILE *f = fopen(path, "r");
        if (!f) {
            // no cpufreq information, do not pin
            return;
        }
        if (fscanf(f, "%ld", &max_freq[i]) != 1) {
            fclose(f);
            return;
        }
        fclose(f);
        if (max_freq[i] > top_freq) {
            top_freq = max_freq[i];
        }
    }
    cpu_set_t set;
    CPU_ZERO(&set);
    int fast = 0;
    for (int i = 0; i < ncpu; i++) {
        if (max_freq[i] * 10 >= top_freq * 9) {
            CPU_SET(i, &set);
            fast++;
        }
    }
    if (fast == 0 || fast == ncpu) {
        // homogeneous or unknown topology, nothing to gain from pinning
        return;
    }
    if (sched_setaffinity(0, sizeof(set), &set) < 0) {
        LOGV("sched_setaffinity failed: %s", strerror(errno));
    }
}

/**
 * 单调时钟毫秒值，用于帧率统计
 */
static inline long now_ms() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long) ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

UVCPreview::UVCPreview(uvc_device_handle_t *devh)
        : mPreviewWindow(NULL),
          mCaptureWindow(NULL),
          mDeviceHandle(devh),
          requestWidth(DEFAULT_PREVIEW_WIDTH),
          requestHeight(DEFAULT_PREVIEW_HEIGHT),
          requestFormatType(DEFAULT_PREVIEW_FORMAT_TYPE),
          requestFps(DEFAULT_PREVIEW_FPS),
          frameWidth(DEFAULT_PREVIEW_WIDTH),
          frameHeight(DEFAULT_PREVIEW_HEIGHT),
          frameBytes(DEFAULT_PREVIEW_WIDTH * DEFAULT_PREVIEW_HEIGHT * 2),    // YUYV
          frameFormatType(DEFAULT_PREVIEW_FRAME_TYPE),
          previewBytes(DEFAULT_PREVIEW_WIDTH * DEFAULT_PREVIEW_HEIGHT * PREVIEW_PIXEL_BYTES),
          previewFormat(WINDOW_FORMAT_RGBA_8888),
          mIsRunning(false),
          mIsCapturing(false),
          captureQueu(NULL),
          mFrameCallbackObj(NULL),
          mFrameCallbackFunc(NULL),
          mFrameCallbackFuncI420(NULL),
          callbackPixelBytes(2),
          statRecvFrames(0),
          statRecvStartMs(0),
          statDrawnFrames(0),
          statDrawnStartMs(0),
          preview_thread(0),
          capture_thread(0),
          mStillImageCallbackObj(NULL) {

    ENTER();
    istillimagecallback_fields.onStillImage = NULL;
    pthread_cond_init(&preview_sync, NULL);
    pthread_mutex_init(&preview_mutex, NULL);
    pthread_mutex_init(&start_stop_mutex, NULL);
//
    pthread_cond_init(&capture_sync, NULL);
    pthread_mutex_init(&capture_mutex, NULL);
//
    pthread_mutex_init(&pool_mutex, NULL);
    EXIT();
}

/**
 * delete a global reference of a callback object,
 * attaching the current thread to the JavaVM when it is not a Java thread
 */
static void releaseCallbackRef(jobject obj) {
    if (UNLIKELY(!obj)) {
        return;
    }
    JavaVM *vm = getVM();
    if (UNLIKELY(!vm)) {
        return;
    }
    JNIEnv *env = getEnv();
    bool attached = false;
    if (!env) {
        if (vm->AttachCurrentThread(&env, NULL) != JNI_OK) {
            return;
        }
        attached = true;
    }
    env->DeleteGlobalRef(obj);
    if (attached) {
        vm->DetachCurrentThread();
    }
}

UVCPreview::~UVCPreview() {

    ENTER();
    if (mPreviewWindow)
        ANativeWindow_release(mPreviewWindow);
    mPreviewWindow = NULL;
    if (mCaptureWindow)
        ANativeWindow_release(mCaptureWindow);
    mCaptureWindow = NULL;
    /* stopPreview() joins the preview and the capture thread, so the callbacks are
     * not in use anymore and the global references created by the JNI layer can be
     * deleted, even when the Java side did not unregister them */
    pthread_mutex_lock(&capture_mutex);
    {
        releaseCallbackRef(mFrameCallbackObj);
        mFrameCallbackObj = NULL;
        iframecallback_fields.onFrame = NULL;
        releaseCallbackRef(mStillImageCallbackObj);
        mStillImageCallbackObj = NULL;
        istillimagecallback_fields.onStillImage = NULL;
    }
    pthread_mutex_unlock(&capture_mutex);
    clearPreviewFrame();
    clearCaptureFrame();
    clear_pool();
    pthread_mutex_destroy(&start_stop_mutex);
    pthread_mutex_destroy(&preview_mutex);
    pthread_cond_destroy(&preview_sync);
    pthread_mutex_destroy(&capture_mutex);
    pthread_cond_destroy(&capture_sync);
    pthread_mutex_destroy(&pool_mutex);
    EXIT();
}

/**
 * get uvc_frame_t from frame pool
 * if pool is empty, create new frame
 * this function does not confirm the frame size
 * and you may need to confirm the size
 */
uvc_frame_t *UVCPreview::get_frame(size_t data_bytes) {
    uvc_frame_t *frame = NULL;
    pthread_mutex_lock(&pool_mutex);
    {
        if (!mFramePool.isEmpty()) {
            frame = mFramePool.last();
        }
    }
    pthread_mutex_unlock(&pool_mutex);
    if UNLIKELY(!frame) {
        LOGI("allocate new frame");
        frame = uvc_allocate_frame(data_bytes);
    } else {
        uvc_ensure_frame_size(frame, data_bytes);
    }
    return frame;
}

void UVCPreview::recycle_frame(uvc_frame_t *frame) {
    pthread_mutex_lock(&pool_mutex);
    if (LIKELY(mFramePool.size() < FRAME_POOL_SZ)) {
        mFramePool.put(frame);
        frame = NULL;
    }
    pthread_mutex_unlock(&pool_mutex);
    if (UNLIKELY(frame)) {
        uvc_free_frame(frame);
    }
}


void UVCPreview::init_pool(size_t data_bytes) {
    ENTER();

    clear_pool();
    pthread_mutex_lock(&pool_mutex);
    {
        for (int i = 0; i < FRAME_POOL_SZ; i++) {
            mFramePool.put(uvc_allocate_frame(data_bytes));
        }
    }
    pthread_mutex_unlock(&pool_mutex);

    EXIT();
}

void UVCPreview::clear_pool() {
    ENTER();

    pthread_mutex_lock(&pool_mutex);
    {
        const int n = mFramePool.size();
        for (int i = 0; i < n; i++) {
            uvc_free_frame(mFramePool[i]);
        }
        mFramePool.clear();
    }
    pthread_mutex_unlock(&pool_mutex);
    EXIT();
}

inline const bool UVCPreview::isRunning() const { return mIsRunning; }

static uvc_frame_format getFrameFormatByType(int frameType) {
    enum uvc_frame_format frame_format;

    switch (frameType) {
        case UVC_VS_FRAME_UNCOMPRESSED:
            frame_format = UVC_FRAME_FORMAT_UNCOMPRESSED;
            break;
        case UVC_VS_FRAME_MJPEG:
            frame_format = UVC_FRAME_FORMAT_MJPEG;
            break;
        case UVC_VS_FRAME_FRAME_BASED:
            frame_format = UVC_FRAME_FORMAT_H264;
            break;
        default:
            frame_format = UVC_FRAME_FORMAT_YUYV;
            break;
    }

    return frame_format;
}

int UVCPreview::setPreviewSize(int width, int height, int frameType, int fps) {
    ENTER();

    int result = 0;

    enum uvc_frame_format frame_format = getFrameFormatByType(frameType);

    requestWidth = width;
    requestHeight = height;
    requestFps = fps;
    requestFormatType = frameType;

    uvc_stream_ctrl_t ctrl;
    result = uvc_get_stream_ctrl_format_size(
            mDeviceHandle, &ctrl,
            frame_format,
            width, height, fps);

#if LOCAL_DEBUG
    uvc_print_stream_ctrl(&ctrl, stderr);
#endif

    RETURN(result, int);
}

int UVCPreview::setPreviewDisplay(ANativeWindow *preview_window) {
    ENTER();
    pthread_mutex_lock(&preview_mutex);
    {
        if (mPreviewWindow != preview_window) {
            if (mPreviewWindow)
                ANativeWindow_release(mPreviewWindow);
            mPreviewWindow = preview_window;
            if (LIKELY(mPreviewWindow)) {
                ANativeWindow_setBuffersGeometry(mPreviewWindow,
                                                 frameWidth, frameHeight, previewFormat);
            }
        }
    }
    pthread_mutex_unlock(&preview_mutex);
    RETURN(0, int);
}

int UVCPreview::setFrameCallback(JNIEnv *env, jobject frame_callback_obj, int pixel_format) {

    ENTER();
    pthread_mutex_lock(&capture_mutex);
    {
        if (isRunning() && isCapturing()) {
            mIsCapturing = false;
            if (mFrameCallbackObj) {
                pthread_cond_signal(&capture_sync);
                pthread_cond_wait(&capture_sync, &capture_mutex);    // wait finishing capturing
            }
        }
        if (!env->IsSameObject(mFrameCallbackObj, frame_callback_obj)) {
            iframecallback_fields.onFrame = NULL;
            if (mFrameCallbackObj) {
                env->DeleteGlobalRef(mFrameCallbackObj);
            }
            mFrameCallbackObj = frame_callback_obj;
            if (frame_callback_obj) {
                // get method IDs of Java object for callback
                jclass clazz = env->GetObjectClass(frame_callback_obj);
                if (LIKELY(clazz)) {
                    iframecallback_fields.onFrame = env->GetMethodID(clazz,
                                                                     "onFrame",
                                                                     "(Ljava/nio/ByteBuffer;)V");
                } else {
                    LOGW("failed to get object class");
                }
                env->ExceptionClear();
                if (!iframecallback_fields.onFrame) {
                    LOGE("Can't find IFrameCallback#onFrame");
                    env->DeleteGlobalRef(frame_callback_obj);
                    mFrameCallbackObj = frame_callback_obj = NULL;
                }
            }
        }
        if (frame_callback_obj) {
            mPixelFormat = pixel_format;
            callbackPixelFormatChanged();
        }
    }
    pthread_mutex_unlock(&capture_mutex);
    RETURN(0, int);
}

int UVCPreview::setStillImageCallback(JNIEnv *env, jobject still_image_callback_obj) {

    ENTER();
    pthread_mutex_lock(&capture_mutex);
    {
        if (!env->IsSameObject(mStillImageCallbackObj, still_image_callback_obj)) {
            istillimagecallback_fields.onStillImage = NULL;
            if (mStillImageCallbackObj) {
                env->DeleteGlobalRef(mStillImageCallbackObj);
            }
            mStillImageCallbackObj = still_image_callback_obj;
            if (still_image_callback_obj) {
                // get method IDs of Java object for callback
                jclass clazz = env->GetObjectClass(still_image_callback_obj);
                if (LIKELY(clazz)) {
                    istillimagecallback_fields.onStillImage = env->GetMethodID(clazz,
                                                                               "onStillImage",
                                                                               "([BIII)V");
                } else {
                    LOGW("failed to get object class");
                }
                env->ExceptionClear();
                if (!istillimagecallback_fields.onStillImage) {
                    LOGE("Can't find IStillImageCallback#onStillImage");
                    env->DeleteGlobalRef(still_image_callback_obj);
                    mStillImageCallbackObj = still_image_callback_obj = NULL;
                }
            }
        } else if (still_image_callback_obj) {
            /* same callback already registered, the newly created global ref is not used */
            env->DeleteGlobalRef(still_image_callback_obj);
        }
    }
    pthread_mutex_unlock(&capture_mutex);
    RETURN(0, int);
}

void UVCPreview::callbackPixelFormatChanged() {
    mFrameCallbackFunc = NULL;
    mFrameCallbackFuncI420 = NULL;
    const size_t sz = requestWidth * requestHeight;
    switch (mPixelFormat) {
        case PIXEL_FORMAT_RAW:
            LOGI("PIXEL_FORMAT_RAW:");
            callbackPixelBytes = sz * 2;
            mFrameCallbackFunc = uvc_rgbx_to_yuyv;
            mFrameCallbackFuncI420 = uvc_i420_to_yuyv;
            break;
        case PIXEL_FORMAT_YUV:
            LOGI("PIXEL_FORMAT_YUV:");
            callbackPixelBytes = sz * 2;
            mFrameCallbackFunc = uvc_rgbx_to_yuyv;
            mFrameCallbackFuncI420 = uvc_i420_to_yuyv;
            break;
        case PIXEL_FORMAT_NV12:
            LOGI("PIXEL_FORMAT_NV12:");
            mFrameCallbackFunc = uvc_rgbx_to_nv12;
            mFrameCallbackFuncI420 = uvc_i420_to_nv12;
            callbackPixelBytes = (sz * 3) / 2;
            break;
        case PIXEL_FORMAT_NV21:
            LOGI("PIXEL_FORMAT_NV21:");
            mFrameCallbackFunc = uvc_rgbx_to_nv21;
            mFrameCallbackFuncI420 = uvc_i420_to_nv21;
            callbackPixelBytes = (sz * 3) / 2;
            break;
        case PIXEL_FORMAT_RGB:
            LOGI("PIXEL_FORMAT_RGB:");
            mFrameCallbackFunc = uvc_rgbx_to_rgb;
            mFrameCallbackFuncI420 = uvc_i420_to_rgb;
            callbackPixelBytes = sz * 3;
            break;
        case PIXEL_FORMAT_RGB565:
            LOGI("PIXEL_FORMAT_RGB565:");
            mFrameCallbackFunc = uvc_rgbx_to_rgb565;
            mFrameCallbackFuncI420 = uvc_i420_to_rgb565;
            callbackPixelBytes = sz * 2;
            break;
        case PIXEL_FORMAT_RGBX:
            LOGI("PIXEL_FORMAT_RGBX:");
            mFrameCallbackFuncI420 = uvc_i420_to_rgbx;
            callbackPixelBytes = sz * 4;
            break;
        case PIXEL_FORMAT_BGR:
            LOGI("PIXEL_FORMAT_BGR:");
            mFrameCallbackFunc = uvc_rgbx_to_bgr;
            mFrameCallbackFuncI420 = uvc_i420_to_bgr;
            callbackPixelBytes = sz * 3;
            break;
    }
}

void UVCPreview::clearDisplay() {
    ENTER();

    ANativeWindow_Buffer buffer;
    pthread_mutex_lock(&capture_mutex);
    {
        if (LIKELY(mCaptureWindow)) {
            if (LIKELY(ANativeWindow_lock(mCaptureWindow, &buffer, NULL) == 0)) {
                uint8_t *dest = (uint8_t *) buffer.bits;
                const size_t bytes = buffer.width * PREVIEW_PIXEL_BYTES;
                const int stride = buffer.stride * PREVIEW_PIXEL_BYTES;
                for (int i = 0; i < buffer.height; i++) {
                    memset(dest, 0, bytes);
                    dest += stride;
                }
                ANativeWindow_unlockAndPost(mCaptureWindow);
            }
        }
    }
    pthread_mutex_unlock(&capture_mutex);
    pthread_mutex_lock(&preview_mutex);
    {
        if (LIKELY(mPreviewWindow)) {
            if (LIKELY(ANativeWindow_lock(mPreviewWindow, &buffer, NULL) == 0)) {
                uint8_t *dest = (uint8_t *) buffer.bits;
                const size_t bytes = buffer.width * PREVIEW_PIXEL_BYTES;
                const int stride = buffer.stride * PREVIEW_PIXEL_BYTES;
                for (int i = 0; i < buffer.height; i++) {
                    memset(dest, 0, bytes);
                    dest += stride;
                }
                ANativeWindow_unlockAndPost(mPreviewWindow);
            }
        }
    }
    pthread_mutex_unlock(&preview_mutex);

    EXIT();
}

int UVCPreview::startPreview() {
    ENTER();

    int result = EXIT_FAILURE;
    pthread_mutex_lock(&start_stop_mutex);
    if (!isRunning()) {
        mIsRunning = true;
        pthread_mutex_lock(&preview_mutex);
        {
            if (LIKELY(mPreviewWindow)) {
                result = pthread_create(&preview_thread, NULL, preview_thread_func, (void *) this);
                pthread_setname_np(preview_thread, "preview_thread");
            }
        }
        pthread_mutex_unlock(&preview_mutex);
        if (UNLIKELY(result != EXIT_SUCCESS)) {
            LOGW("UVCCamera::window does not exist/already running/could not create thread etc.");
            mIsRunning = false;
            preview_thread = 0;
            pthread_mutex_lock(&preview_mutex);
            {
                pthread_cond_signal(&preview_sync);
            }
            pthread_mutex_unlock(&preview_mutex);
        }
    }
    pthread_mutex_unlock(&start_stop_mutex);
    RETURN(result, int);
}

int UVCPreview::stopPreview() {
    ENTER();
    pthread_mutex_lock(&start_stop_mutex);
    if (LIKELY(isRunning())) {
        mIsRunning = false;
        pthread_cond_signal(&preview_sync);
        pthread_cond_signal(&capture_sync);
        /* 先把线程句柄取走并清零再 join：已 join 的 pthread_t 再次 join 会触发
         * bionic 的 "invalid pthread_t ... passed to pthread_join" 并 abort。
         * 反复启停相机时（例如 capture 线程只在某次会话里创建过），句柄
         * 不清零就会在后续的 stopPreview 中重复 join。 */
        pthread_t capture = capture_thread;
        pthread_t preview = preview_thread;
        capture_thread = 0;
        preview_thread = 0;
        if (capture && pthread_join(capture, NULL) != EXIT_SUCCESS) {
            LOGW("UVCPreview::terminate capture thread: pthread_join failed");
        }
        if (preview && pthread_join(preview, NULL) != EXIT_SUCCESS) {
            LOGW("UVCPreview::terminate preview thread: pthread_join failed");
        }
        clearDisplay();
    }
    clearPreviewFrame();
    clearCaptureFrame();
    pthread_mutex_lock(&preview_mutex);
    if (mPreviewWindow) {
        ANativeWindow_release(mPreviewWindow);
        mPreviewWindow = NULL;
    }
    pthread_mutex_unlock(&preview_mutex);
    pthread_mutex_lock(&capture_mutex);
    if (mCaptureWindow) {
        ANativeWindow_release(mCaptureWindow);
        mCaptureWindow = NULL;
    }
    pthread_mutex_unlock(&capture_mutex);
    pthread_mutex_unlock(&start_stop_mutex);
    RETURN(0, int);
}

//**********************************************************************
//
//**********************************************************************
// expected payload size in bytes of an uncompressed frame, returns 0 for the
// variable length formats (e.g. MJPEG) or unknown formats so that the size check is skipped
static size_t get_expected_frame_bytes(const uvc_frame_t *frame) {
    const size_t pixels = (size_t) frame->width * (size_t) frame->height;
    // RGBX/RGB565 是 uvc_compat.h 中基于整型的伪枚举值，转成 int 再 switch，
    // 避免 clang -Wswitch 报 case 值不在 enum uvc_frame_format 中
    switch ((int) frame->frame_format) {
        case UVC_FRAME_FORMAT_YUYV:
        case UVC_FRAME_FORMAT_UYVY:
        case UVC_FRAME_FORMAT_RGB565:
        case UVC_FRAME_FORMAT_GRAY16:
            return pixels * 2;
        case UVC_FRAME_FORMAT_RGB:
        case UVC_FRAME_FORMAT_BGR:
            return pixels * 3;
        case UVC_FRAME_FORMAT_RGBX:
            return pixels * 4;
        case UVC_FRAME_FORMAT_GRAY8:
            return pixels;
        case UVC_FRAME_FORMAT_NV12:
        case UVC_FRAME_FORMAT_NV21:
        case UVC_FRAME_FORMAT_I420:
            return pixels * 3 / 2;
        case UVC_FRAME_FORMAT_P010:
            return pixels * 3;
        default:
            return 0;
    }
}

void UVCPreview::uvc_preview_frame_callback(uvc_frame_t *frame, void *vptr_args) {
    UVCPreview *preview = reinterpret_cast<UVCPreview *>(vptr_args);
    // debug: report the frames arriving from the camera, including broken ones
    {
        static long dbgCb = 0;
        static long dbgDrop = 0;
        dbgCb++;
        bool broken = UNLIKELY(!preview->isRunning() || !frame || !frame->frame_format
                               || !frame->data || !frame->data_bytes);
        if (!broken) {
            const size_t expected_bytes = get_expected_frame_bytes(frame);
            broken = (frame->width != preview->frameWidth) || (frame->height != preview->frameHeight)
                     || (expected_bytes && (frame->data_bytes < expected_bytes));
        }
        if (broken) {
            if (++dbgDrop <= 10) {
                __android_log_print(ANDROID_LOG_INFO, "UVC_FPS",
                                    "cb drop#%ld fmt=%d %dx%d bytes=%u running=%d expect=%dx%d",
                                    dbgDrop,
                                    frame ? (int) frame->frame_format : -1,
                                    frame ? (int) frame->width : -1,
                                    frame ? (int) frame->height : -1,
                                    frame ? (unsigned) frame->data_bytes : 0,
                                    preview->isRunning() ? 1 : 0,
                                    preview->frameWidth, preview->frameHeight);
            }
            return;
        }
        if (dbgCb <= 5 || dbgCb % 120 == 0) {
            __android_log_print(ANDROID_LOG_INFO, "UVC_FPS",
                                "cb#%ld fmt=%d %dx%d bytes=%u",
                                dbgCb, (int) frame->frame_format,
                                (int) frame->width, (int) frame->height,
                                (unsigned) frame->data_bytes);
        }
    }
    if UNLIKELY(!preview->isRunning() || !frame || !frame->frame_format || !frame->data ||
                !frame->data_bytes)
        return;
    {
        // drop the broken/incomplete frame
        const size_t expected_bytes = get_expected_frame_bytes(frame);
        if (UNLIKELY((frame->width != preview->frameWidth) || (frame->height != preview->frameHeight)
                     || (expected_bytes && (frame->data_bytes < expected_bytes)))) {
#if LOCAL_DEBUG
            LOGD("broken frame!:format=%d,actual_bytes=%u/%u(%d,%d/%d,%d)",
                 frame->frame_format, (unsigned) frame->data_bytes, (unsigned) expected_bytes,
                 frame->width, frame->height, preview->frameWidth, preview->frameHeight);
#endif
            return;
        }
    }
    if (LIKELY(preview->isRunning())) {
        uvc_frame_t *copy = preview->get_frame(frame->data_bytes);
        if (UNLIKELY(!copy)) {
#if LOCAL_DEBUG
            LOGE("uvc_callback:unable to allocate duplicate frame!");
#endif
            return;
        }
        uvc_error_t ret = uvc_duplicate_frame(frame, copy);
        if (UNLIKELY(ret)) {
            preview->recycle_frame(copy);
            return;
        }
        preview->addPreviewFrame(copy);
    }
    // debug: count the frames delivered by the camera, including the frames the
    // preview pipeline is not able to draw, and log the rate every 2 seconds
    {
        const long now = now_ms();
        if (preview->statRecvStartMs == 0) {
            preview->statRecvStartMs = now;
        }
        preview->statRecvFrames++;
        const long elapsed = now - preview->statRecvStartMs;
        if (elapsed >= 2000) {
            __android_log_print(ANDROID_LOG_INFO, "UVC_FPS",
                                "recv fps=%.2f frames=%ld elapsed=%ldms",
                                preview->statRecvFrames * 1000.0f / elapsed, preview->statRecvFrames, elapsed);
            preview->statRecvFrames = 0;
            preview->statRecvStartMs = now;
        }
    }
}

void UVCPreview::addPreviewFrame(uvc_frame_t *frame) {

    pthread_mutex_lock(&preview_mutex);
    if (isRunning()) {
        if (previewFrames.size() < MAX_FRAME) {
            previewFrames.put(frame);
            frame = NULL;
            pthread_cond_signal(&preview_sync);
        }
    }
    pthread_mutex_unlock(&preview_mutex);
    if (frame) {
        recycle_frame(frame);
    }
}

uvc_frame_t *UVCPreview::waitPreviewFrame() {
    uvc_frame_t *frame = NULL;
    pthread_mutex_lock(&preview_mutex);
    {
        if (!previewFrames.size()) {
            pthread_cond_wait(&preview_sync, &preview_mutex);
        }
        if (LIKELY(isRunning() && previewFrames.size() > 0)) {
            frame = previewFrames.remove(0);
        }
    }
    pthread_mutex_unlock(&preview_mutex);
    return frame;
}

void UVCPreview::clearPreviewFrame() {
    pthread_mutex_lock(&preview_mutex);
    {
        for (int i = 0; i < previewFrames.size(); i++)
            recycle_frame(previewFrames[i]);
        previewFrames.clear();
    }
    pthread_mutex_unlock(&preview_mutex);
}

void *UVCPreview::preview_thread_func(void *vptr_args) {
    int result;

    ENTER();
    boostStreamingThread();
    UVCPreview *preview = reinterpret_cast<UVCPreview *>(vptr_args);
    if (LIKELY(preview)) {
        /* the still images are delivered on this thread, so attach it once for the
         * whole preview session instead of on every still image. do not rely on the
         * graphics stack attaching it when the first frame is drawn. */
        JavaVM *vm = getVM();
        JavaVMAttachArgs args;
        args.version = JNI_VERSION_1_6;
        args.name = (char *) "preview_thread";
        args.group = NULL;
        JNIEnv *env = NULL;
        const bool attached = vm && (vm->AttachCurrentThread(&env, &args) == JNI_OK);
        uvc_stream_ctrl_t ctrl;
        result = preview->prepare_preview(&ctrl);
        if (LIKELY(!result)) {
            preview->do_preview(&ctrl);
        }
        if (attached) {
            vm->DetachCurrentThread();
        }
    }
    PRE_EXIT();
    pthread_exit(NULL);
}

int UVCPreview::prepare_preview(uvc_stream_ctrl_t *ctrl) {
    uvc_error_t result;

    ENTER();
    result = uvc_get_stream_ctrl_format_size(mDeviceHandle, ctrl,
                                             getFrameFormatByType(requestFormatType),
                                             requestWidth, requestHeight,
                                             requestFps
    );
    if (LIKELY(!result)) {
#if LOCAL_DEBUG
        uvc_print_stream_ctrl(ctrl, stderr);
#endif
        uvc_frame_desc_t *frame_desc;
        frame_desc = uvc_find_frame_desc(mDeviceHandle, ctrl->bFormatIndex, ctrl->bFrameIndex);
        if (LIKELY(frame_desc != NULL)) {
            frameWidth = frame_desc->wWidth;
            frameHeight = frame_desc->wHeight;
            frameFormatType = frame_desc->bDescriptorSubtype;
            // output the actual negotiated parameters
            LOGI("negotiated: bcdUVC=0x%04x, frame_format=%d, size=%dx%d, interval=%u, bFormatIndex=%u, bFrameIndex=%u, maxFrame=%u, maxPayload=%u",
                 uvc_get_spec_version(mDeviceHandle),
                 (int) uvc_frame_format_for_guid(frame_desc->parent->guidFormat),
                 frameWidth, frameHeight,
                 (unsigned) ctrl->dwFrameInterval,
                 (unsigned) ctrl->bFormatIndex, (unsigned) ctrl->bFrameIndex,
                 (unsigned) ctrl->dwMaxVideoFrameSize, (unsigned) ctrl->dwMaxPayloadTransferSize);
            LOGI("frameSize=(%d,%d)@%s", frameWidth, frameHeight,
                 (requestFormatType == UVC_VS_FRAME_MJPEG ? "MJPEG" : "YUYV"));
            pthread_mutex_lock(&preview_mutex);
            if (LIKELY(mPreviewWindow)) {
                ANativeWindow_setBuffersGeometry(mPreviewWindow,
                                                 frameWidth, frameHeight, previewFormat);
            }
            pthread_mutex_unlock(&preview_mutex);
        } else {
            frameWidth = requestWidth;
            frameHeight = requestHeight;
            frameFormatType = requestFormatType;
        }
        frameBytes = frameWidth * frameHeight * (frameFormatType == UVC_VS_FRAME_MJPEG ? 4 : 2);
        previewBytes = frameWidth * frameHeight * PREVIEW_PIXEL_BYTES;
    } else {
        LOGE("could not negotiate with camera:err=%d", result);
    }
    RETURN(result, int);
}

void UVCPreview::do_preview(uvc_stream_ctrl_t *ctrl) {
    ENTER();

//    time_t c_start, c_end;
    uvc_frame_t *frame = NULL;
    uvc_frame_t *frame_yuv = NULL;
    uvc_frame_t *frame_mjpeg = NULL;
    int result = uvc_start_streaming(
            mDeviceHandle, ctrl, uvc_preview_frame_callback, (void *) this, 0);
    __android_log_print(ANDROID_LOG_INFO, "UVC_FPS", "start_streaming result=%d", result);

    if (LIKELY(!result)) {
        clearPreviewFrame();
        // debug: restart the frame rate statistics for the new preview session
        statRecvFrames = 0;
        statRecvStartMs = 0;
        statDrawnFrames = 0;
        statDrawnStartMs = 0;
        pthread_create(&capture_thread, NULL, capture_thread_func, (void *) this);
        pthread_setname_np(capture_thread, "capture_thread");

#if LOCAL_DEBUG
        LOGI("Streaming...");
#endif
        if (frameFormatType == UVC_VS_FRAME_MJPEG) {
            // MJPEG mode
            for (; LIKELY(isRunning());) {
                frame_mjpeg = waitPreviewFrame();
                if (LIKELY(frame_mjpeg)) {
//                    frame = get_frame(frame_mjpeg->width * frame_mjpeg->height * 2);
//                    c_start = clock();
                    // decode straight to I420, only the preview surface needs RGBX and the
                    // capture callbacks convert from I420 without an extra RGBX hop
                    const size_t frame_pixels = frame_mjpeg->width * frame_mjpeg->height;
                    uvc_frame_t *frame_i420 = get_frame((frame_pixels * 3) / 2);
                    result = uvc_mjpeg2i420_tj(frame_mjpeg, frame_i420);
                    if (UNLIKELY(result == UVC_ERROR_NOT_SUPPORTED)) {
                        // e.g. 4:2:2 MJPEG, the plane layout does not fit, use the RGBX path
                        recycle_frame(frame_i420);
                        frame = get_frame(frame_pixels * PREVIEW_PIXEL_BYTES);
                        result = uvc_mjpeg2rgbx_tj(frame_mjpeg, frame);
                        if (LIKELY(!result)) {
                            draw_preview_one(frame, &mPreviewWindow);
                            if (!addCaptureFrame(frame)) {
                                recycle_frame(frame);
                            }
                        } else {
                            recycle_frame(frame);
                        }
                    } else if (LIKELY(!result)) {
//                    c_end = clock();
//                    LOGI("uvc_mjpeg2i420 time: %f", (double) (c_end - c_start) / CLOCKS_PER_SEC);
                        frame = get_frame(frame_pixels * PREVIEW_PIXEL_BYTES);
                        if (LIKELY(!uvc_i420_to_rgbx(frame_i420, frame))) {
                            draw_preview_one(frame, &mPreviewWindow);
                        }
                        recycle_frame(frame);
                        if (!addCaptureFrame(frame_i420)) {
                            recycle_frame(frame_i420);
                        }
                    } else {
                        recycle_frame(frame_i420);
                    }
                    recycle_frame(frame_mjpeg);
                }
            }
        } else {
            // yuvyv mode
            for (; LIKELY(isRunning());) {
                frame_yuv = waitPreviewFrame();
                if (LIKELY(frame_yuv)) {
                    frame = get_frame(frame_yuv->width * frame_yuv->height * PREVIEW_PIXEL_BYTES);
//                    c_start = clock();
                    // dispatch on frame->frame_format (YUYV/UYVY/NV12/NV21/I420/P010 ...) => RGBX
                    result = uvc_frame2rgbx(frame_yuv, frame);
//                    c_end = clock();
//                    LOGI("uvc_frame2rgbx time: %f", (double) (c_end - c_start) / CLOCKS_PER_SEC);

                    if (LIKELY(!result)) {
                        draw_preview_one(frame, &mPreviewWindow);
                        if (!addCaptureFrame(frame)) {
                            recycle_frame(frame);
                        }
                    } else {
                        recycle_frame(frame);
                    }
                    recycle_frame(frame_yuv);
                }
            }
        }
        pthread_cond_signal(&capture_sync);
#if LOCAL_DEBUG
        LOGI("preview_thread_func:wait for all callbacks complete");
#endif
        uvc_stop_streaming(mDeviceHandle);
#if LOCAL_DEBUG
        LOGI("Streaming finished");
#endif
    } else {
        LOGE("failed start_streaming (%d)", result);
    }

    EXIT();
}

// transfer specific frame data to the Surface(ANativeWindow)
int copyToSurface(uvc_frame_t *frame, ANativeWindow **window) {
    // ENTER();
    int result = 0;
    if (LIKELY(*window)) {
        ANativeWindow_Buffer buffer;
        if (LIKELY(ANativeWindow_lock(*window, &buffer, NULL) == 0)) {

            if (frame->width >= buffer.stride) {
                memcpy(buffer.bits, frame->data,
                       buffer.width * buffer.height * PREVIEW_PIXEL_BYTES);
            } else {
                for (int i = 0; i < buffer.height; i++) {
                    memcpy((uint8_t *) buffer.bits + i * buffer.stride * PREVIEW_PIXEL_BYTES,
                           (uint8_t *) frame->data + i * buffer.width * PREVIEW_PIXEL_BYTES,
                           buffer.width * PREVIEW_PIXEL_BYTES);
                }
            }

            ANativeWindow_unlockAndPost(*window);
        } else {
            result = -1;
        }
    } else {
        result = -1;
    }
    return result; //RETURN(result, int);
}

void UVCPreview::draw_preview_one(uvc_frame_t *frame, ANativeWindow **window) {
    // ENTER();

    pthread_mutex_lock(&preview_mutex);
    {
        if (LIKELY(*window != NULL)) {
            if (LIKELY(copyToSurface(frame, window) == 0)) {
                // debug: count the frames actually drawn to the preview surface
                const long now = now_ms();
                if (statDrawnStartMs == 0) {
                    statDrawnStartMs = now;
                }
                statDrawnFrames++;
                const long elapsed = now - statDrawnStartMs;
                if (elapsed >= 2000) {
                    __android_log_print(ANDROID_LOG_INFO, "UVC_FPS",
                                        "draw fps=%.2f frames=%ld elapsed=%ldms",
                                        statDrawnFrames * 1000.0f / elapsed, statDrawnFrames, elapsed);
                    statDrawnFrames = 0;
                    statDrawnStartMs = now;
                }
            }
        }
    }
    pthread_mutex_unlock(&preview_mutex);

    //RETURN();
}

//======================================================================
//
//======================================================================
inline const bool UVCPreview::isCapturing() const { return mIsCapturing; }

int UVCPreview::setCaptureDisplay(ANativeWindow *capture_window) {
    ENTER();
    pthread_mutex_lock(&capture_mutex);
    {
        if (isRunning() && isCapturing()) {
            mIsCapturing = false;
            if (mCaptureWindow) {
                pthread_cond_signal(&capture_sync);
                pthread_cond_wait(&capture_sync, &capture_mutex);    // wait finishing capturing
            }
        }
        if (mCaptureWindow != capture_window) {
            // release current Surface if already assigned.
            if (UNLIKELY(mCaptureWindow))
                ANativeWindow_release(mCaptureWindow);
            mCaptureWindow = capture_window;
            // if you use Surface came from MediaCodec#createInputSurface
            // you could not change window format at least when you use
            // ANativeWindow_lock / ANativeWindow_unlockAndPost
            // to write frame data to the Surface...
            // So we need check here.
            if (mCaptureWindow) {
                int32_t window_format = ANativeWindow_getFormat(mCaptureWindow);
                if ((window_format != WINDOW_FORMAT_RGB_565)
                    && (previewFormat == WINDOW_FORMAT_RGB_565)) {
                    LOGE("window format mismatch, cancelled movie capturing.");
                    ANativeWindow_release(mCaptureWindow);
                    mCaptureWindow = NULL;
                }
            }
        }
    }
    pthread_mutex_unlock(&capture_mutex);
    RETURN(0, int);
}

bool UVCPreview::addCaptureFrame(uvc_frame_t *frame) {
    bool result = false;
    pthread_mutex_lock(&capture_mutex);
    if (LIKELY(isRunning())) {
        // keep only latest one
        if (captureQueu) {
            recycle_frame(captureQueu);
        }
        captureQueu = frame;
        pthread_cond_broadcast(&capture_sync);
        result = true;
    }
    pthread_mutex_unlock(&capture_mutex);
    return result;
}

/**
 * get frame data for capturing, if not exist, block and wait
 */
uvc_frame_t *UVCPreview::waitCaptureFrame() {
    uvc_frame_t *frame = NULL;
    pthread_mutex_lock(&capture_mutex);
    {
        if (!captureQueu) {
            pthread_cond_wait(&capture_sync, &capture_mutex);
        }
        if (LIKELY(isRunning() && captureQueu)) {
            frame = captureQueu;
            captureQueu = NULL;
        }
    }
    pthread_mutex_unlock(&capture_mutex);
    return frame;
}

/**
 * clear drame data for capturing
 */
void UVCPreview::clearCaptureFrame() {
    pthread_mutex_lock(&capture_mutex);
    {
        if (captureQueu)
            recycle_frame(captureQueu);
        captureQueu = NULL;
    }
    pthread_mutex_unlock(&capture_mutex);
}

//======================================================================
/*
 * thread function
 * @param vptr_args pointer to UVCPreview instance
 */
// static
void *UVCPreview::capture_thread_func(void *vptr_args) {
    int result;

    ENTER();
    boostStreamingThread();
    UVCPreview *preview = reinterpret_cast<UVCPreview *>(vptr_args);
    if (LIKELY(preview)) {
        JavaVM *vm = getVM();
        JNIEnv *env;
        // attach to JavaVM
        vm->AttachCurrentThread(&env, NULL);
        preview->do_capture(env);    // never return until finish previewing
        // detach from JavaVM
        vm->DetachCurrentThread();
        MARK("DetachCurrentThread");
    }
    PRE_EXIT();
    pthread_exit(NULL);
}

/**
 * the actual function for capturing
 */
void UVCPreview::do_capture(JNIEnv *env) {

    ENTER();

    clearCaptureFrame();
    callbackPixelFormatChanged();
    for (; isRunning();) {
        mIsCapturing = true;
        if (mCaptureWindow) {
            do_capture_surface(env);
        } else {
            do_capture_idle_loop(env);
        }
        pthread_cond_broadcast(&capture_sync);
    }    // end of for (; isRunning() ;)
    EXIT();
}

void UVCPreview::do_capture_idle_loop(JNIEnv *env) {
    ENTER();

    for (; isRunning() && isCapturing();) {
        do_capture_callback(env, waitCaptureFrame());
    }

    EXIT();
}

/**
 * write frame data to Surface for capturing
 */
void UVCPreview::do_capture_surface(JNIEnv *env) {
    ENTER();

    uvc_frame_t *frame = NULL;

    for (; isRunning() && isCapturing();) {
        frame = waitCaptureFrame();
        if (LIKELY(frame)) {
            if LIKELY(isCapturing()) {
                if (LIKELY(mCaptureWindow)) {
                    // the capture surface expects RGBA, MJPEG frames arrive as I420
                    uvc_frame_t *surface_frame = frame;
                    if (frame->frame_format == UVC_FRAME_FORMAT_I420) {
                        surface_frame = get_frame(
                                frame->width * frame->height * PREVIEW_PIXEL_BYTES);
                        if (UNLIKELY(!surface_frame || uvc_i420_to_rgbx(frame, surface_frame))) {
                            if (surface_frame) {
                                recycle_frame(surface_frame);
                            }
                            surface_frame = NULL;
                        }
                    }
                    if (LIKELY(surface_frame)) {
                        copyToSurface(surface_frame, &mCaptureWindow);
                        if (surface_frame != frame) {
                            recycle_frame(surface_frame);
                        }
                    }
                }
            }
            do_capture_callback(env, frame);
        }
    }

    if (mCaptureWindow) {
        ANativeWindow_release(mCaptureWindow);
        mCaptureWindow = NULL;
    }

    EXIT();
}

/**
* call IFrameCallback#onFrame if needs
 */
void UVCPreview::do_capture_callback(JNIEnv *env, uvc_frame_t *frame) {
//    ENTER();

    if (LIKELY(frame)) {
        uvc_frame_t *callback_frame = frame;
        if (mFrameCallbackObj && iframecallback_fields.onFrame) {
            // MJPEG frames are decoded to I420, the YUV cameras still deliver RGBX
            const convFunc_t conv = (frame->frame_format == UVC_FRAME_FORMAT_I420)
                                    ? mFrameCallbackFuncI420 : mFrameCallbackFunc;
            if (conv) {
                callback_frame = get_frame(callbackPixelBytes);
                if (LIKELY(callback_frame)) {
                    int b = conv(frame, callback_frame);
                    recycle_frame(frame);
                    if (UNLIKELY(b)) {
                        LOGW("failed to convert for callback frame");
                        goto SKIP;
                    }
                } else {
                    LOGW("failed to allocate for callback frame");
                    callback_frame = frame;
                    goto SKIP;
                }
            }
            jobject buf = env->NewDirectByteBuffer(callback_frame->data, callbackPixelBytes);
            env->CallVoidMethod(mFrameCallbackObj, iframecallback_fields.onFrame, buf);
            env->ExceptionClear();
            env->DeleteLocalRef(buf);
        }
        SKIP:
        recycle_frame(callback_frame);
    }
//    EXIT();
}

int UVCPreview::triggerStillImage() {
    ENTER();

    /* libuvc 0.0.9 does not track the in stream still image payload
     * (UVC_STREAM_STI), so a triggered still image can not be told apart from
     * the video frames and would be truncated to the video frame size. */
    LOGW("triggerStillImage: still image capture is not supported by libuvc 0.0.9");
    RETURN(UVC_ERROR_NOT_SUPPORTED, int);
}
