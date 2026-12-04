# Android build config for the upstream libusb submodule (tag v1.0.30).
#
# UVCAndroid needs the Android-specific build flags (raw descriptor access on
# non-rooted devices) that the upstream android/jni/libusb.mk does not set by
# default, so the module definition is kept here instead of including the
# upstream file.  The upstream android/jni/Android.mk is intentionally not
# used because it also builds the example and test programs.

LOCAL_PATH := $(call my-dir)
LIBUSB_ROOT_REL := ../../libusb
LIBUSB_ROOT_ABS := $(LOCAL_PATH)/../../libusb

# libusb

include $(CLEAR_VARS)

LOCAL_SRC_FILES := \
  $(LIBUSB_ROOT_REL)/libusb/core.c \
  $(LIBUSB_ROOT_REL)/libusb/descriptor.c \
  $(LIBUSB_ROOT_REL)/libusb/hotplug.c \
  $(LIBUSB_ROOT_REL)/libusb/io.c \
  $(LIBUSB_ROOT_REL)/libusb/sync.c \
  $(LIBUSB_ROOT_REL)/libusb/strerror.c \
  $(LIBUSB_ROOT_REL)/libusb/os/linux_usbfs.c \
  $(LIBUSB_ROOT_REL)/libusb/os/events_posix.c \
  $(LIBUSB_ROOT_REL)/libusb/os/threads_posix.c \
  $(LIBUSB_ROOT_REL)/libusb/os/linux_netlink.c

LOCAL_C_INCLUDES += \
  $(LIBUSB_ROOT_ABS)/android \
  $(LIBUSB_ROOT_ABS)/libusb \
  $(LIBUSB_ROOT_ABS)/libusb/os

LOCAL_EXPORT_C_INCLUDES := \
  $(LIBUSB_ROOT_ABS) \
  $(LIBUSB_ROOT_ABS)/libusb

LOCAL_CFLAGS := -fvisibility=hidden -pthread -DANDROID_NDK -DACCESS_RAW_DESCRIPTORS
LOCAL_CFLAGS += -O3 -fstrict-aliasing -fprefetch-loop-arrays

LOCAL_LDLIBS := -llog

# 模块名需与产物名 libusb.so 去掉 lib 前缀后一致，否则 AGP 传入的
# ndk-build 目标（usb）找不到对应模块，见 libjpeg-turbo/Android.mk 中的说明。
LOCAL_MODULE := usb

LOCAL_LDFLAGS += -Wl,-z,max-page-size=16384
LOCAL_LDFLAGS += -Wl,-z,common-page-size=16384

include $(BUILD_SHARED_LIBRARY)
