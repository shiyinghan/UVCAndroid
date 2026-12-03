PROJ_PATH	:= $(call my-dir)
BUILD_PATH	:= $(PROJ_PATH)/build

# Android build glue for the pristine upstream submodules (libjpeg-turbo,
# libusb, libuvc) lives in ./build instead of inside the submodule trees.
include $(CLEAR_VARS)
include $(BUILD_PATH)/libjpeg-turbo/Android.mk
include $(PROJ_PATH)/libyuv/Android.mk
include $(BUILD_PATH)/libusb/Android.mk
include $(BUILD_PATH)/libuvc/Android.mk
include $(PROJ_PATH)/UVCCamera/Android.mk
