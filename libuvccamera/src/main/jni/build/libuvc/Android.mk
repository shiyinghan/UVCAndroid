# Android build config for the upstream libuvc submodule (tag v0.0.9).
#
# Upstream 0.0.9 ships no Android build files, so the module definition lives
# here.  A generated libuvc_config.h is provided by this directory instead of
# the CMake configure step.

UVC_ROOT := $(call my-dir)/../../libuvc
UVC_GLUE_INCLUDES := $(call my-dir)/include

######################################################################
# libuvc_static.a
######################################################################
LOCAL_PATH := $(UVC_ROOT)
include $(CLEAR_VARS)

LOCAL_MODULE := libuvc_static

LOCAL_C_INCLUDES := \
    $(UVC_ROOT)/include \
    $(UVC_ROOT)/include/libuvc \
    $(UVC_ROOT)/src \
    $(UVC_GLUE_INCLUDES)

LOCAL_EXPORT_C_INCLUDES := \
    $(UVC_ROOT)/include \
    $(UVC_ROOT)/include/libuvc \
    $(UVC_GLUE_INCLUDES)

LOCAL_CFLAGS := -DANDROID_NDK $(LOCAL_C_INCLUDES:%=-I%)
LOCAL_CFLAGS += -O3 -fstrict-aliasing -fprefetch-loop-arrays
# 采用上游支持的宏覆盖方式（等价 CMake 的 -DLIBUVC_PACKETS_PER_TRANSFER_MAX=4），不改源码
LOCAL_CFLAGS += -DLIBUVC_PACKETS_PER_TRANSFER_MAX=4
# 参照 Android UVCCamera/libuvc 卡死问题的解决方式：降低排队 transfer 数量。
# uvc_stream_stop() 会无限等待所有 transfer 在回调中被释放，个别 transfer 在
# libusb_cancel_transfer 返回 LIBUSB_ERROR_NOT_FOUND 后永不回调，等待队列越长
# 越容易卡死在 stopPreview/release。上游默认 100，这里取 5（等价 CMake 的
# -DLIBUVC_NUM_TRANSFER_BUFS=5），不改源码。
LOCAL_CFLAGS += -DLIBUVC_NUM_TRANSFER_BUFS=5

LOCAL_ARM_MODE := arm

LOCAL_SHARED_LIBRARIES := jpeg-turbo usb

LOCAL_SRC_FILES := \
    src/ctrl.c \
    src/ctrl-gen.c \
    src/device.c \
    src/diag.c \
    src/frame.c \
    src/frame-mjpeg.c \
    src/init.c \
    src/misc.c \
    src/stream.c

LOCAL_DISABLE_FATAL_LINKER_WARNINGS := true

include $(BUILD_STATIC_LIBRARY)

######################################################################
# libuvc.so
######################################################################
LOCAL_PATH := $(call my-dir)
include $(CLEAR_VARS)

LOCAL_MODULE := uvc
LOCAL_MODULE_FILENAME := libuvc

LOCAL_EXPORT_C_INCLUDES := \
    $(UVC_ROOT)/include \
    $(UVC_ROOT)/include/libuvc \
    $(UVC_GLUE_INCLUDES)

LOCAL_WHOLE_STATIC_LIBRARIES := libuvc_static
LOCAL_SHARED_LIBRARIES := jpeg-turbo usb

LOCAL_LDLIBS := -llog -landroid

LOCAL_DISABLE_FATAL_LINKER_WARNINGS := true

LOCAL_LDFLAGS += -Wl,-z,max-page-size=16384
LOCAL_LDFLAGS += -Wl,-z,common-page-size=16384

include $(BUILD_SHARED_LIBRARY)
