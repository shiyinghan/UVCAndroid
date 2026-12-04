#ifndef UVC_CAMERA_CONVERTHELPER_H
#define UVC_CAMERA_CONVERTHELPER_H

#include <libyuv.h>
// libjpeg-turbo/include/turbojpeg.h is a stale 2.x copy, the sources in this repo are 3.x,
// so include the real 3.x header to keep the API/ABI consistent with the linked library
#include <src/turbojpeg.h>
#include "libUVCCamera.h"
#include "uvc_compat.h"

/* libuvc 0.0.9 defines uvc_ensure_frame_size() in src/frame.c but does not
 * declare it in a public header, so declare it here for the JNI sources. */
#ifdef __cplusplus
extern "C" {
#endif
uvc_error_t uvc_ensure_frame_size(uvc_frame_t *frame, size_t need_bytes);
#ifdef __cplusplus
}
#endif

#define PIXEL_RGB565        2
#define PIXEL_UYVY            2
#define PIXEL_YUYV            2
#define PIXEL_NV21            1.5
#define PIXEL_RGB            3
#define PIXEL_BGR            3
#define PIXEL_RGBX            4

int uvc_mjpeg2rgbx_tj(uvc_frame_t *in, uvc_frame_t *out);

/** decode an MJPEG frame straight into I420, returns UVC_ERROR_NOT_SUPPORTED
 * when the JPEG is not 4:2:0 subsampled and the caller has to fall back */
int uvc_mjpeg2i420_tj(uvc_frame_t *in, uvc_frame_t *out);

int uvc_frame2rgbx(uvc_frame_t *in, uvc_frame_t *out);

/* libuvc 0.0.9 has no uvc_any2rgbx(), implemented in ConvertHelper.cpp */
int uvc_any2rgbx(uvc_frame_t *in, uvc_frame_t *out);

int uvc_i420_to_rgbx(uvc_frame_t *in, uvc_frame_t *out);

int uvc_i420_to_yuyv(uvc_frame_t *in, uvc_frame_t *out);

int uvc_i420_to_nv12(uvc_frame_t *in, uvc_frame_t *out);

int uvc_i420_to_nv21(uvc_frame_t *in, uvc_frame_t *out);

int uvc_i420_to_rgb(uvc_frame_t *in, uvc_frame_t *out);

int uvc_i420_to_rgb565(uvc_frame_t *in, uvc_frame_t *out);

int uvc_i420_to_bgr(uvc_frame_t *in, uvc_frame_t *out);


int uvc_rgbx_to_yuyv(uvc_frame_t *in, uvc_frame_t *out);

int uvc_rgbx_to_nv12(uvc_frame_t *in, uvc_frame_t *out);

int uvc_rgbx_to_nv21(uvc_frame_t *in, uvc_frame_t *out);

int uvc_rgbx_to_rgb(uvc_frame_t *in, uvc_frame_t *out);

int uvc_rgbx_to_rgb565(uvc_frame_t *in, uvc_frame_t *out);

int uvc_rgbx_to_bgr(uvc_frame_t *in, uvc_frame_t *out);

#endif //UVC_CAMERA_CONVERTHELPER_H
