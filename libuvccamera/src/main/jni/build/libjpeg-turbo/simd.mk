######################################################################
# libjpeg-simd.a (upstream libjpeg-turbo submodule sources)
######################################################################
SIMD_GLUE_PATH := $(call my-dir)
LOCAL_PATH := $(call my-dir)/../../libjpeg-turbo/simd
include $(CLEAR_VARS)

LOCAL_MODULE := jpeg-simd

LOCAL_C_INCLUDES := \
    $(LOCAL_PATH)/ \
    $(LOCAL_PATH)/nasm \
    $(LOCAL_PATH)/../src \
    $(SIMD_GLUE_PATH)

LOCAL_EXPORT_C_INCLUDES := \
    $(LOCAL_PATH)/ \
    $(LOCAL_PATH)/nasm \
    $(LOCAL_PATH)/../src \
    $(SIMD_GLUE_PATH)

LOCAL_CFLAGS := $(LOCAL_C_INCLUDES:%=-I%)
LOCAL_CFLAGS += -DANDROID_NDK

LOCAL_ARM_MODE := arm

LOCAL_ASMFLAGS += -DELF

MY_ARM_SRC_FILES = \
    arm/jccolor-neon.c \
    arm/jcgray-neon.c \
    arm/jcphuff-neon.c \
    arm/jcsample-neon.c \
    arm/jdcolor-neon.c \
    arm/jdmerge-neon.c \
    arm/jdsample-neon.c \
    arm/jfdctfst-neon.c \
    arm/jfdctint-neon.c \
    arm/jidctfst-neon.c \
    arm/jidctint-neon.c \
    arm/jidctred-neon.c \
    arm/jquanti-neon.c

MY_ARM32_SRC_FILES = \
    arm/aarch32/jchuff-neon.c \
    arm/aarch32/jsimdcpu.c

MY_ARM64_SRC_FILES = \
    arm/aarch64/jchuff-neon.c \
    arm/aarch64/jsimdcpu.c

ifeq ($(TARGET_ARCH_ABI),armeabi-v7a)
LOCAL_SRC_FILES += $(MY_ARM_SRC_FILES)
LOCAL_SRC_FILES += $(MY_ARM32_SRC_FILES)
LOCAL_SRC_FILES += jsimd.c

LOCAL_CFLAGS += \
    -DSIZEOF_SIZE_T=4 \
    -DWITH_SIMD=1

endif

ifeq ($(TARGET_ARCH_ABI),arm64-v8a)
# define NEON_INTRINSICS
LOCAL_CFLAGS += -DNEON_INTRINSICS
# enable NEON
LOCAL_ARM_NEON := true
LOCAL_SRC_FILES += $(MY_ARM_SRC_FILES)
LOCAL_SRC_FILES += $(MY_ARM64_SRC_FILES)
LOCAL_SRC_FILES += jsimd.c

LOCAL_CFLAGS += \
    -DSIZEOF_SIZE_T=8 \
    -DWITH_SIMD=1

endif

# x86/x86_64 are built without SIMD (no NASM in the NDK), see Android.mk

LOCAL_CPPFLAGS += -Wno-incompatible-pointer-types

LOCAL_DISABLE_FATAL_LINKER_WARNINGS := true

include $(BUILD_STATIC_LIBRARY)
