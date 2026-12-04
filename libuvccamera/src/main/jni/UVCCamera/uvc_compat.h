/*
 * uvc_compat.h
 *
 * Compatibility layer that lets this JNI code build against libuvc 0.0.9.
 * libuvc 0.0.9 lacks a few APIs this project was written against; the
 * functions declared here are implemented in uvc_compat.cpp, except
 * uvc_find_frame_desc() which libuvc exports without a public prototype.
 */
#ifndef UVC_COMPAT_H_
#define UVC_COMPAT_H_

#include "libUVCCamera.h"

/* frame formats that libuvc 0.0.9 does not define.
 * these values are private to this JNI layer and never reach libuvc. */
/* pseudo frame formats used inside this JNI layer only, libuvc 0.0.9 has no
 * RGBX/RGB565 entries. The values must stay inside the enum range of
 * enum uvc_frame_format (0..31) and must not collide with libuvc formats. */
#define UVC_FRAME_FORMAT_RGBX    ((enum uvc_frame_format)30)
#define UVC_FRAME_FORMAT_RGB565  ((enum uvc_frame_format)31)

#ifdef __cplusplus
extern "C" {
#endif

/* exported by libuvc 0.0.9 but missing from its public header */
uvc_frame_desc_t *uvc_find_frame_desc(uvc_device_handle_t *devh,
                                      uint16_t format_id, uint16_t frame_id);

uvc_error_t uvc_get_white_balance_component2(uvc_device_handle_t *devh,
                                             uint32_t *wb_compo,
                                             enum uvc_req_code req_code);

uvc_error_t uvc_set_white_balance_component2(uvc_device_handle_t *devh,
                                             uint32_t wb_compo);

#ifdef __cplusplus
}
#endif

#endif /* UVC_COMPAT_H_ */
