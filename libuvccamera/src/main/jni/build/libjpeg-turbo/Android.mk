# ndk-build glue for the upstream libjpeg-turbo submodule (tag 3.2.1).
#
# The submodule is kept as a clean upstream checkout, so the build rules and
# the CMake-generated configuration headers that UVCAndroid needs live here
# instead of inside the submodule.

MY_LOCAL_PATH := $(call my-dir)
JPEG_ROOT := $(MY_LOCAL_PATH)/../../libjpeg-turbo

######################################################################
# jpeg-simd.a
# the NDK does not ship NASM, so the x86/x86_64 assembly kernels are not built
# and those ABIs use the plain C code paths
######################################################################
ifneq ($(TARGET_ARCH_ABI),x86)
ifneq ($(TARGET_ARCH_ABI),x86_64)
LOCAL_PATH := $(MY_LOCAL_PATH)
include $(CLEAR_VARS)
include $(MY_LOCAL_PATH)/simd.mk
endif
endif

######################################################################
# jpeg-turbo212_static.a
######################################################################
LOCAL_PATH := $(JPEG_ROOT)
include $(CLEAR_VARS)

# the list of static libraries modules on which the current module depends
ifneq ($(TARGET_ARCH_ABI),x86)
ifneq ($(TARGET_ARCH_ABI),x86_64)
LOCAL_STATIC_LIBRARIES += jpeg-simd
endif
endif

LOCAL_MODULE := jpeg-turbo212_static

LOCAL_C_INCLUDES := \
    $(JPEG_ROOT) \
    $(JPEG_ROOT)/src \
    $(JPEG_ROOT)/simd \
    $(MY_LOCAL_PATH)

# include path that propagates to module's consumer
LOCAL_EXPORT_C_INCLUDES := \
    $(JPEG_ROOT) \
    $(JPEG_ROOT)/src \
    $(MY_LOCAL_PATH)

LOCAL_CFLAGS := $(LOCAL_C_INCLUDES:%=-I%)
LOCAL_CFLAGS += -DANDROID_NDK

LOCAL_ARM_MODE := arm

LOCAL_ASMFLAGS += -DELF

LOCAL_SRC_FILES := \
    src/jcapimin.c \
    src/wrapper/jcapistd-8.c \
    src/wrapper/jcapistd-12.c \
    src/wrapper/jcapistd-16.c \
    src/wrapper/jccoefct-8.c \
    src/wrapper/jccoefct-12.c \
    src/wrapper/jccolor-8.c \
    src/wrapper/jccolor-12.c \
    src/wrapper/jccolor-16.c \
    src/wrapper/jcdctmgr-8.c \
    src/wrapper/jcdctmgr-12.c \
    src/wrapper/jcdiffct-8.c \
    src/wrapper/jcdiffct-12.c \
    src/wrapper/jcdiffct-16.c \
    src/jchuff.c \
    src/jcicc.c \
    src/jcinit.c \
    src/jclhuff.c \
    src/wrapper/jclossls-8.c \
    src/wrapper/jclossls-12.c \
    src/wrapper/jclossls-16.c \
    src/wrapper/jcmainct-8.c \
    src/wrapper/jcmainct-12.c \
    src/wrapper/jcmainct-16.c \
    src/jcmarker.c \
    src/jcmaster.c \
    src/jcomapi.c \
    src/jcparam.c \
    src/jcphuff.c \
    src/wrapper/jcprepct-8.c \
    src/wrapper/jcprepct-12.c \
    src/wrapper/jcprepct-16.c \
    src/wrapper/jcsample-8.c \
    src/wrapper/jcsample-12.c \
    src/wrapper/jcsample-16.c \
    src/jctrans.c \
    src/jdapimin.c \
    src/wrapper/jdapistd-8.c \
    src/wrapper/jdapistd-12.c \
    src/wrapper/jdapistd-16.c \
    src/jdatadst.c \
    src/jdatasrc.c \
    src/wrapper/jdcoefct-8.c \
    src/wrapper/jdcoefct-12.c \
    src/wrapper/jdcolor-8.c \
    src/wrapper/jdcolor-12.c \
    src/wrapper/jdcolor-16.c \
    src/wrapper/jddctmgr-8.c \
    src/wrapper/jddctmgr-12.c \
    src/wrapper/jddiffct-8.c \
    src/wrapper/jddiffct-12.c \
    src/wrapper/jddiffct-16.c \
    src/jdhuff.c \
    src/jdicc.c \
    src/jdinput.c \
    src/jdlhuff.c \
    src/wrapper/jdlossls-8.c \
    src/wrapper/jdlossls-12.c \
    src/wrapper/jdlossls-16.c \
    src/wrapper/jdmainct-8.c \
    src/wrapper/jdmainct-12.c \
    src/wrapper/jdmainct-16.c \
    src/jdmarker.c \
    src/jdmaster.c \
    src/wrapper/jdmerge-8.c \
    src/wrapper/jdmerge-12.c \
    src/jdphuff.c \
    src/wrapper/jdpostct-8.c \
    src/wrapper/jdpostct-12.c \
    src/wrapper/jdpostct-16.c \
    src/wrapper/jdsample-8.c \
    src/wrapper/jdsample-12.c \
    src/wrapper/jdsample-16.c \
    src/jdtrans.c \
    src/jerror.c \
    src/jfdctflt.c \
    src/wrapper/jfdctfst-8.c \
    src/wrapper/jfdctfst-12.c \
    src/wrapper/jfdctint-8.c \
    src/wrapper/jfdctint-12.c \
    src/wrapper/jidctflt-8.c \
    src/wrapper/jidctflt-12.c \
    src/wrapper/jidctfst-8.c \
    src/wrapper/jidctfst-12.c \
    src/wrapper/jidctint-8.c \
    src/wrapper/jidctint-12.c \
    src/wrapper/jidctred-8.c \
    src/wrapper/jidctred-12.c \
    src/jmemmgr.c \
    src/jmemnobs.c \
    src/jpeg_nbits.c \
    src/wrapper/jquant1-8.c \
    src/wrapper/jquant1-12.c \
    src/wrapper/jquant2-8.c \
    src/wrapper/jquant2-12.c \
    src/wrapper/jutils-8.c \
    src/wrapper/jutils-12.c \
    src/wrapper/jutils-16.c

LOCAL_SRC_FILES += \
    src/jaricom.c \
    src/jcarith.c \
    src/jdarith.c

LOCAL_SRC_FILES += \
    src/turbojpeg.c \
    src/transupp.c \
    src/jdatadst-tj.c \
    src/jdatasrc-tj.c \
    src/rdbmp.c \
    src/wrapper/rdpng-8.c \
    src/wrapper/rdpng-12.c \
    src/wrapper/rdpng-16.c \
    src/wrapper/rdppm-8.c \
    src/wrapper/rdppm-12.c \
    src/wrapper/rdppm-16.c \
    src/wrbmp.c \
    src/wrapper/wrpng-8.c \
    src/wrapper/wrpng-12.c \
    src/wrapper/wrpng-16.c \
    src/wrapper/wrppm-8.c \
    src/wrapper/wrppm-12.c \
    src/wrapper/wrppm-16.c

# bundled spng + zlib (PNG support for the TurboJPEG file I/O API)
LOCAL_SRC_FILES += \
    src/spng/spng.c \
    src/spng/zlib/adler32.c \
    src/spng/zlib/compress.c \
    src/spng/zlib/crc32.c \
    src/spng/zlib/deflate.c \
    src/spng/zlib/inffast.c \
    src/spng/zlib/inflate.c \
    src/spng/zlib/inftrees.c \
    src/spng/zlib/trees.c \
    src/spng/zlib/zutil.c

ifeq ($(TARGET_ARCH_ABI),armeabi)

LOCAL_CFLAGS += \
    -DSIZEOF_SIZE_T=4 \

else ifeq ($(TARGET_ARCH_ABI),armeabi-v7a)

LOCAL_CFLAGS += \
    -DSIZEOF_SIZE_T=4 \
    -DWITH_SIMD=1 \

else ifeq ($(TARGET_ARCH_ABI),arm64-v8a)

LOCAL_CFLAGS += \
    -DSIZEOF_SIZE_T=8 \
    -DWITH_SIMD=1 \

else ifeq ($(TARGET_ARCH_ABI),x86_64)

LOCAL_CFLAGS += \
    -DSIZEOF_SIZE_T=8

else ifeq ($(TARGET_ARCH_ABI),x86)

LOCAL_CFLAGS += \
    -DSIZEOF_SIZE_T=4

endif

LOCAL_CFLAGS += \
    -DBMP_SUPPORTED -DPPM_SUPPORTED -DPNG_SUPPORTED -DSPNG_STATIC -DZ_PREFIX

LOCAL_CPPFLAGS += -Wno-incompatible-pointer-types

LOCAL_DISABLE_FATAL_LINKER_WARNINGS := true

LOCAL_LDFLAGS += -Wl,-z,max-page-size=16384
LOCAL_LDFLAGS += -Wl,-z,common-page-size=16384

include $(BUILD_STATIC_LIBRARY)

######################################################################
# libjpeg-turbo.so
######################################################################
LOCAL_PATH := $(MY_LOCAL_PATH)
include $(CLEAR_VARS)

LOCAL_EXPORT_C_INCLUDES := \
    $(JPEG_ROOT) \
    $(JPEG_ROOT)/src \
    $(MY_LOCAL_PATH)

LOCAL_DISABLE_FATAL_LINKER_WARNINGS := true

LOCAL_LDLIBS := -L$(SYSROOT)/usr/lib -ldl

LOCAL_WHOLE_STATIC_LIBRARIES = jpeg-turbo212_static

# AGP 把构建产物的 .so 文件名去掉 lib 前缀后当作 ndk-build 的目标名传给
# ndk-build，若模块名与产物名不一致（例如 jpeg-turbo212 + LOCAL_MODULE_FILENAME），
# 会出现 "No rule to make target 'jpeg-turbo'"，因此模块名必须与产物名一致。
LOCAL_MODULE := jpeg-turbo
LOCAL_LDFLAGS += -Wl,-z,max-page-size=16384
LOCAL_LDFLAGS += -Wl,-z,common-page-size=16384
include $(BUILD_SHARED_LIBRARY)
