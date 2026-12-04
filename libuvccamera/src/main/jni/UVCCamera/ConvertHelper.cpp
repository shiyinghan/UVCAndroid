#include "ConvertHelper.h"
#include <pthread.h>

#define THROW(action, message) { \
  LOGI("ERROR in line %d while %s:\n%s\n", __LINE__, action, message); \
  retval = -1;  goto fail; \
}

#define THROW_TJ(action)  THROW(action, tjGetErrorStr2(tjInstance))

#define THROW_UNIX(action)  THROW(action, strerror(errno))

#define WARN_TJ(action)  { \
  LOGW("ERROR in line %d while %s:\n%s\n", __LINE__, action, tjGetErrorStr2(tjInstance)); \
}

#define DEBUG_TJ(action)  { \
  LOGD("ERROR in line %d while %s:\n%s\n", __LINE__, action, tjGetErrorStr2(tjInstance)); \
}

const char *subsampName[TJ_NUMSAMP] = {
        "4:4:4", "4:2:2", "4:2:0", "Grayscale", "4:4:0", "4:1:1"
};

const char *colorspaceName[TJ_NUMCS] = {
        "RGB", "YCbCr", "GRAY", "CMYK", "YCCK"
};

// libjpeg-turbo 3.x: reuse a single decompressor instance for all frames
// instead of creating/destroying it for every frame
static pthread_mutex_t tj_mutex = PTHREAD_MUTEX_INITIALIZER;
static tjhandle tj_instance = NULL;

int convert_mjpeg_to_rgbx_tj(void *in, int inSize, void *out, int width, int height) {
    int retval = UVC_SUCCESS;
    int flags = 0;
    int pixelFormat = TJPF_RGBX;
    int inSubsamp, inColorspace;
    int _width, _height;
    const unsigned char *jpegBuf = (const unsigned char *) (in);
    unsigned char *dstBuf = (unsigned char *) (out);

    pthread_mutex_lock(&tj_mutex);
    if (!tj_instance && (tj_instance = tjInitDecompress()) == NULL) {
        LOGE("initializing decompressor failed");
        pthread_mutex_unlock(&tj_mutex);
        return UVC_ERROR_OTHER;
    }

    // reject images bigger than the negotiated frame size to avoid a
    // decompression bomb from a corrupted/malicious MJPEG stream
    if (tj3Set(tj_instance, TJPARAM_MAXPIXELS, width * height) < 0) {
        LOGW("unable to set TJPARAM_MAXPIXELS: %s", tjGetErrorStr2(tj_instance));
    }

    if (tjDecompressHeader3(tj_instance, jpegBuf, inSize, &_width, &_height,
                            &inSubsamp, &inColorspace) < 0) {
        DEBUG_TJ("reading JPEG header failed");
        retval = UVC_ERROR_INVALID_PARAM;
        goto fail;
    }

    if (_width != width || _height != height) {
        DEBUG_TJ("reading JPEG header error size");
        retval = UVC_ERROR_INVALID_PARAM;
        goto fail;
    }

    if (tjDecompress2(tj_instance, jpegBuf, inSize, dstBuf, width, 0,
                      height, pixelFormat, flags) < 0) {
        DEBUG_TJ("decompressing JPEG image");
        retval = UVC_ERROR_INVALID_PARAM;
        goto fail;
    }
    pthread_mutex_unlock(&tj_mutex);
    return retval;

    fail:
    // the decompressor instance is not reliable after an error, destroy it so that
    // a fresh one is created by the next call
    tjDestroy(tj_instance);
    tj_instance = NULL;
    pthread_mutex_unlock(&tj_mutex);
    return retval;
}

/**
 * decode an MJPEG frame directly into the I420 planes of the destination buffer.
 * only 4:2:0 JPEGs are accepted, any other subsampling has to be handled by the
 * caller through the RGBX path.
 *
 * @return UVC_SUCCESS, UVC_ERROR_NOT_SUPPORTED for non 4:2:0 JPEGs or an error code
 */
int convert_mjpeg_to_i420_tj(void *in, int inSize, void *out, int width, int height) {
    int retval = UVC_SUCCESS;
    int inSubsamp;
    int _width, _height;
    const unsigned char *jpegBuf = (const unsigned char *) (in);
    const int chroma_width = (width + 1) / 2;
    const int chroma_height = (height + 1) / 2;
    unsigned char *dstBuf = (unsigned char *) (out);
    unsigned char *dstPlanes[3];
    int strides[3];

    dstPlanes[0] = dstBuf;
    strides[0] = width;
    dstPlanes[1] = dstBuf + width * height;
    strides[1] = chroma_width;
    dstPlanes[2] = dstPlanes[1] + chroma_width * chroma_height;
    strides[2] = chroma_width;

    pthread_mutex_lock(&tj_mutex);
    if (!tj_instance && (tj_instance = tjInitDecompress()) == NULL) {
        LOGE("initializing decompressor failed");
        pthread_mutex_unlock(&tj_mutex);
        return UVC_ERROR_OTHER;
    }

    if (tj3Set(tj_instance, TJPARAM_MAXPIXELS, width * height) < 0) {
        LOGW("unable to set TJPARAM_MAXPIXELS: %s", tjGetErrorStr2(tj_instance));
    }

    if (tj3DecompressHeader(tj_instance, jpegBuf, inSize) < 0) {
        DEBUG_TJ("reading JPEG header failed");
        retval = UVC_ERROR_INVALID_PARAM;
        goto fail;
    }

    _width = tj3Get(tj_instance, TJPARAM_JPEGWIDTH);
    _height = tj3Get(tj_instance, TJPARAM_JPEGHEIGHT);
    inSubsamp = tj3Get(tj_instance, TJPARAM_SUBSAMP);
    if (_width != width || _height != height) {
        DEBUG_TJ("reading JPEG header error size");
        retval = UVC_ERROR_INVALID_PARAM;
        goto fail;
    }
    if (inSubsamp != TJSAMP_420) {
        // the plane layout above only fits 4:2:0, let the caller use the RGBX path
        pthread_mutex_unlock(&tj_mutex);
        return UVC_ERROR_NOT_SUPPORTED;
    }

    if (tj3DecompressToYUVPlanes8(tj_instance, jpegBuf, inSize, dstPlanes, strides) < 0) {
        DEBUG_TJ("decompressing JPEG image to I420");
        retval = UVC_ERROR_INVALID_PARAM;
        goto fail;
    }
    pthread_mutex_unlock(&tj_mutex);
    return retval;

    fail:
    tjDestroy(tj_instance);
    tj_instance = NULL;
    pthread_mutex_unlock(&tj_mutex);
    return retval;
}

/** @brief Convert an MJPEG frame to RGBX
 * @ingroup frame
 *
 * @param in MJPEG frame
 * @param out RGBX frame
 */
int uvc_mjpeg2rgbx_tj(uvc_frame_t *in, uvc_frame_t *out) {
    if (in->frame_format != UVC_FRAME_FORMAT_MJPEG)
        return UVC_ERROR_INVALID_PARAM;

    const int pixel_byte = 4;

    if (uvc_ensure_frame_size(out, in->width * in->height * pixel_byte) < 0)
        return UVC_ERROR_NO_MEM;

    out->width = in->width;
    out->height = in->height;
    out->frame_format = UVC_FRAME_FORMAT_RGBX;
    out->step = in->width * pixel_byte;
    out->sequence = in->sequence;
    out->capture_time = in->capture_time;
    out->capture_time_finished = in->capture_time_finished;
    out->source = in->source;

    return convert_mjpeg_to_rgbx_tj(in->data, in->data_bytes, out->data, out->width, out->height);
}

/** @brief Convert an MJPEG frame to I420 (4:2:0 only)
 * @ingroup frame
 *
 * @param in MJPEG frame
 * @param out I420 frame
 */
int uvc_mjpeg2i420_tj(uvc_frame_t *in, uvc_frame_t *out) {
    if (in->frame_format != UVC_FRAME_FORMAT_MJPEG)
        return UVC_ERROR_INVALID_PARAM;

    const int width = in->width;
    const int height = in->height;

    if (uvc_ensure_frame_size(out, (width * height * 3) / 2) < 0)
        return UVC_ERROR_NO_MEM;

    int result = convert_mjpeg_to_i420_tj(in->data, in->data_bytes, out->data, width, height);
    if (result)
        return result;

    out->width = width;
    out->height = height;
    out->frame_format = UVC_FRAME_FORMAT_I420;
    out->step = width;
    out->sequence = in->sequence;
    out->capture_time = in->capture_time;
    out->capture_time_finished = in->capture_time_finished;
    out->source = in->source;

    return UVC_SUCCESS;
}

/** @brief Convert an I420 frame to RGBX (ABGR byte order)
 * @ingroup frame
 *
 * @param in I420 frame
 * @param out RGBX frame
 */
int uvc_i420_to_rgbx(uvc_frame_t *in, uvc_frame_t *out) {
    if (in->frame_format != UVC_FRAME_FORMAT_I420)
        return UVC_ERROR_INVALID_PARAM;

    const int width = in->width;
    const int height = in->height;
    const int chroma_width = (width + 1) / 2;
    const int chroma_height = (height + 1) / 2;

    if (uvc_ensure_frame_size(out, width * height * PIXEL_RGBX) < 0)
        return UVC_ERROR_NO_MEM;

    out->width = width;
    out->height = height;
    out->frame_format = UVC_FRAME_FORMAT_RGBX;
    out->step = width * PIXEL_RGBX;
    out->sequence = in->sequence;
    out->capture_time = in->capture_time;
    out->source = in->source;

    const uint8_t *src = (const uint8_t *) in->data;
    const uint8_t *u = src + width * height;
    const uint8_t *v = u + chroma_width * chroma_height;

    return libyuv::I420ToABGR(src, width, u, chroma_width, v, chroma_width,
                              (uint8_t *) out->data, out->step, width, height);
}

/** @brief Convert an I420 frame to YUYV
 * @ingroup frame
 *
 * @param in I420 frame
 * @param out YUYV frame
 */
int uvc_i420_to_yuyv(uvc_frame_t *in, uvc_frame_t *out) {
    if (in->frame_format != UVC_FRAME_FORMAT_I420)
        return UVC_ERROR_INVALID_PARAM;

    const int width = in->width;
    const int height = in->height;
    const int chroma_width = (width + 1) / 2;
    const int chroma_height = (height + 1) / 2;

    if (uvc_ensure_frame_size(out, width * height * PIXEL_YUYV) < 0)
        return UVC_ERROR_NO_MEM;

    out->width = width;
    out->height = height;
    out->frame_format = UVC_FRAME_FORMAT_YUYV;
    out->step = width * PIXEL_YUYV;
    out->sequence = in->sequence;
    out->capture_time = in->capture_time;
    out->source = in->source;

    const uint8_t *src = (const uint8_t *) in->data;
    const uint8_t *u = src + width * height;
    const uint8_t *v = u + chroma_width * chroma_height;

    return libyuv::I420ToYUY2(src, width, u, chroma_width, v, chroma_width,
                              (uint8_t *) out->data, out->step, width, height);
}

/** @brief Convert an I420 frame to NV12
 * @ingroup frame
 *
 * @param in I420 frame
 * @param out NV12 frame
 */
int uvc_i420_to_nv12(uvc_frame_t *in, uvc_frame_t *out) {
    if (in->frame_format != UVC_FRAME_FORMAT_I420)
        return UVC_ERROR_INVALID_PARAM;

    const int width = in->width;
    const int height = in->height;
    const int chroma_width = (width + 1) / 2;
    const int chroma_height = (height + 1) / 2;

    if (uvc_ensure_frame_size(out, (width * height * 3) / 2) < 0)
        return UVC_ERROR_NO_MEM;

    out->width = width;
    out->height = height;
    out->frame_format = UVC_FRAME_FORMAT_NV12;
    out->step = width;
    out->sequence = in->sequence;
    out->capture_time = in->capture_time;
    out->source = in->source;

    const uint8_t *src = (const uint8_t *) in->data;
    const uint8_t *u = src + width * height;
    const uint8_t *v = u + chroma_width * chroma_height;

    return libyuv::I420ToNV12(src, width, u, chroma_width, v, chroma_width,
                              (uint8_t *) out->data, out->step,
                              (uint8_t *) out->data + width * height, out->step,
                              width, height);
}

/** @brief Convert an I420 frame to NV21
 * @ingroup frame
 *
 * @param in I420 frame
 * @param out NV21 frame
 */
int uvc_i420_to_nv21(uvc_frame_t *in, uvc_frame_t *out) {
    if (in->frame_format != UVC_FRAME_FORMAT_I420)
        return UVC_ERROR_INVALID_PARAM;

    const int width = in->width;
    const int height = in->height;
    const int chroma_width = (width + 1) / 2;
    const int chroma_height = (height + 1) / 2;

    if (uvc_ensure_frame_size(out, (width * height * 3) / 2) < 0)
        return UVC_ERROR_NO_MEM;

    out->width = width;
    out->height = height;
    out->frame_format = UVC_FRAME_FORMAT_NV21;
    out->step = width;
    out->sequence = in->sequence;
    out->capture_time = in->capture_time;
    out->source = in->source;

    const uint8_t *src = (const uint8_t *) in->data;
    const uint8_t *u = src + width * height;
    const uint8_t *v = u + chroma_width * chroma_height;

    return libyuv::I420ToNV21(src, width, u, chroma_width, v, chroma_width,
                              (uint8_t *) out->data, out->step,
                              (uint8_t *) out->data + width * height, out->step,
                              width, height);
}

/** @brief Convert an I420 frame to RGB
 * @ingroup frame
 *
 * @param in I420 frame
 * @param out RGB frame
 */
int uvc_i420_to_rgb(uvc_frame_t *in, uvc_frame_t *out) {
    if (in->frame_format != UVC_FRAME_FORMAT_I420)
        return UVC_ERROR_INVALID_PARAM;

    const int width = in->width;
    const int height = in->height;
    const int chroma_width = (width + 1) / 2;
    const int chroma_height = (height + 1) / 2;

    if (uvc_ensure_frame_size(out, width * height * PIXEL_RGB) < 0)
        return UVC_ERROR_NO_MEM;

    out->width = width;
    out->height = height;
    out->frame_format = UVC_FRAME_FORMAT_RGB;
    out->step = width * PIXEL_RGB;
    out->sequence = in->sequence;
    out->capture_time = in->capture_time;
    out->source = in->source;

    const uint8_t *src = (const uint8_t *) in->data;
    const uint8_t *u = src + width * height;
    const uint8_t *v = u + chroma_width * chroma_height;

    return libyuv::I420ToRGB24(src, width, u, chroma_width, v, chroma_width,
                               (uint8_t *) out->data, out->step, width, height);
}

/** @brief Convert an I420 frame to RGB565
 * @ingroup frame
 *
 * @param in I420 frame
 * @param out RGB565 frame
 */
int uvc_i420_to_rgb565(uvc_frame_t *in, uvc_frame_t *out) {
    if (in->frame_format != UVC_FRAME_FORMAT_I420)
        return UVC_ERROR_INVALID_PARAM;

    const int width = in->width;
    const int height = in->height;
    const int chroma_width = (width + 1) / 2;
    const int chroma_height = (height + 1) / 2;

    if (uvc_ensure_frame_size(out, width * height * PIXEL_RGB565) < 0)
        return UVC_ERROR_NO_MEM;

    out->width = width;
    out->height = height;
    out->frame_format = UVC_FRAME_FORMAT_RGB565;
    out->step = width * PIXEL_RGB565;
    out->sequence = in->sequence;
    out->capture_time = in->capture_time;
    out->source = in->source;

    const uint8_t *src = (const uint8_t *) in->data;
    const uint8_t *u = src + width * height;
    const uint8_t *v = u + chroma_width * chroma_height;

    return libyuv::I420ToRGB565(src, width, u, chroma_width, v, chroma_width,
                                (uint8_t *) out->data, out->step, width, height);
}

/** @brief Convert an I420 frame to BGR
 * @ingroup frame
 *
 * @param in I420 frame
 * @param out BGR frame
 */
int uvc_i420_to_bgr(uvc_frame_t *in, uvc_frame_t *out) {
    if (in->frame_format != UVC_FRAME_FORMAT_I420)
        return UVC_ERROR_INVALID_PARAM;

    const int width = in->width;
    const int height = in->height;
    const int chroma_width = (width + 1) / 2;
    const int chroma_height = (height + 1) / 2;

    if (uvc_ensure_frame_size(out, width * height * PIXEL_BGR) < 0)
        return UVC_ERROR_NO_MEM;

    out->width = width;
    out->height = height;
    out->frame_format = UVC_FRAME_FORMAT_BGR;
    out->step = width * PIXEL_BGR;
    out->sequence = in->sequence;
    out->capture_time = in->capture_time;
    out->source = in->source;

    const uint8_t *src = (const uint8_t *) in->data;
    const uint8_t *u = src + width * height;
    const uint8_t *v = u + chroma_width * chroma_height;

    return libyuv::I420ToRGB24(src, width, u, chroma_width, v, chroma_width,
                               (uint8_t *) out->data, out->step, width, height);
}

/** @brief Convert a YUYV/UYVY/RGB/RGBX/MJPEG frame to RGBX.
 * libuvc 0.0.9 does not provide uvc_any2rgbx(), so dispatch here.
 */
int uvc_any2rgbx(uvc_frame_t *in, uvc_frame_t *out) {
    if (!in || !out)
        return UVC_ERROR_INVALID_PARAM;

    // RGBX 是 uvc_compat.h 中基于整型的伪枚举值，转成 int 再 switch，
    // 避免 clang -Wswitch 报 case 值不在 enum uvc_frame_format 中
    switch ((int) in->frame_format) {
        case UVC_FRAME_FORMAT_MJPEG:
            return uvc_mjpeg2rgbx_tj(in, out);
        case UVC_FRAME_FORMAT_RGBX:
            return uvc_duplicate_frame(in, out);
        default:
            break;
    }

    const int width = in->width;
    const int height = in->height;
    if (width <= 0 || height <= 0)
        return UVC_ERROR_INVALID_PARAM;

    if (uvc_ensure_frame_size(out, width * height * PIXEL_RGBX) < 0)
        return UVC_ERROR_NO_MEM;

    out->width = width;
    out->height = height;
    out->frame_format = UVC_FRAME_FORMAT_RGBX;
    out->step = width * PIXEL_RGBX;
    out->sequence = in->sequence;
    out->capture_time = in->capture_time;
    out->capture_time_finished = in->capture_time_finished;
    out->source = in->source;

    const uint8_t *src = (const uint8_t *) in->data;
    uint8_t *dst = (uint8_t *) out->data;
    const int dst_stride = out->step;
    int result = -1;

    switch (in->frame_format) {
        case UVC_FRAME_FORMAT_YUYV:
            result = libyuv::YUY2ToARGB(src, in->step, dst, dst_stride, width, height);
            break;
        case UVC_FRAME_FORMAT_UYVY:
            result = libyuv::UYVYToARGB(src, in->step, dst, dst_stride, width, height);
            break;
        case UVC_FRAME_FORMAT_RGB:
            // RGB payload keeps the byte order of the source, libyuv RAW is RGB in memory
            result = libyuv::RAWToARGB(src, in->step, dst, dst_stride, width, height);
            break;
        default:
            return UVC_ERROR_NOT_SUPPORTED;
    }
    if (result) {
        return UVC_ERROR_INVALID_PARAM;
    }
    // libyuv ARGB is BGRA in memory, RGBX is RGBA in memory
    libyuv::ARGBToABGR(dst, dst_stride, dst, dst_stride, width, height);
    return UVC_SUCCESS;
}

/** @brief Convert an (uncompressed) frame to RGBX, dispatching on frame->frame_format
 * @ingroup frame
 *
 * @param in input frame
 * @param out RGBX frame
 */
int uvc_frame2rgbx(uvc_frame_t *in, uvc_frame_t *out) {
    if (!in || !out)
        return UVC_ERROR_INVALID_PARAM;

    const int width = in->width;
    const int height = in->height;
    if (width <= 0 || height <= 0)
        return UVC_ERROR_INVALID_PARAM;

    switch (in->frame_format) {
        case UVC_FRAME_FORMAT_NV12:
        case UVC_FRAME_FORMAT_NV21:
        case UVC_FRAME_FORMAT_I420:
        case UVC_FRAME_FORMAT_P010:
            break;
        default:
            // YUYV/UYVY/RGB/RGBX/MJPEG are already handled by libuvc
            return uvc_any2rgbx(in, out);
    }

    if (uvc_ensure_frame_size(out, width * height * PIXEL_RGBX) < 0)
        return UVC_ERROR_NO_MEM;

    out->width = width;
    out->height = height;
    out->frame_format = UVC_FRAME_FORMAT_RGBX;
    out->step = width * PIXEL_RGBX;
    out->sequence = in->sequence;
    out->capture_time = in->capture_time;
    out->capture_time_finished = in->capture_time_finished;
    out->source = in->source;

    const uint8_t *src = (const uint8_t *) in->data;
    uint8_t *dst = (uint8_t *) out->data;
    const int dst_stride = out->step;
    int result = -1;

    switch (in->frame_format) {
        case UVC_FRAME_FORMAT_NV12:
            result = libyuv::NV12ToABGR(src, width, src + width * height, width,
                                        dst, dst_stride, width, height);
            break;
        case UVC_FRAME_FORMAT_NV21:
            result = libyuv::NV21ToABGR(src, width, src + width * height, width,
                                        dst, dst_stride, width, height);
            break;
        case UVC_FRAME_FORMAT_I420: {
            const int chroma_width = (width + 1) / 2;
            const int chroma_height = (height + 1) / 2;
            const uint8_t *u = src + width * height;
            const uint8_t *v = u + chroma_width * chroma_height;
            result = libyuv::I420ToABGR(src, width, u, chroma_width, v, chroma_width,
                                        dst, dst_stride, width, height);
            break;
        }
        case UVC_FRAME_FORMAT_P010: {
            const uint16_t *y = (const uint16_t *) src;
            const uint16_t *uv = (const uint16_t *) (src + width * height * 2);
            result = libyuv::P010ToARGBMatrix(y, width, uv, width,
                                              dst, dst_stride, &libyuv::kYuvI601Constants,
                                              width, height);
            if (!result)
                result = libyuv::ARGBToABGR(dst, dst_stride, dst, dst_stride, width, height);
            break;
        }
        default:
            break;
    }

    return result < 0 ? UVC_ERROR_INVALID_PARAM : UVC_SUCCESS;
}


/** @brief Convert a frame from RGBX8888 to YUYV
* @ingroup frame
* @param ini RGBX8888 frame
* @param out YUYV frame
*/
int uvc_rgbx_to_yuyv(uvc_frame_t *in, uvc_frame_t *out) {
    uint8_t *in_data = (uint8_t *) in->data;
    uint8_t *out_data = (uint8_t *) out->data;

    if (in->frame_format != UVC_FRAME_FORMAT_RGBX)
        return UVC_ERROR_INVALID_PARAM;

    if (uvc_ensure_frame_size(out, in->width * in->height * PIXEL_YUYV) < 0)
        return UVC_ERROR_NO_MEM;

    out->width = in->width;
    out->height = in->height;
    out->frame_format = UVC_FRAME_FORMAT_YUYV;
    if (out->library_owns_data)
        out->step = in->width * PIXEL_YUYV;
    out->sequence = in->sequence;
    out->capture_time = in->capture_time;
    out->source = in->source;

    int ret = UVC_SUCCESS;

    ret = libyuv::ARGBToYUY2Matrix(in_data, in->step,
                                   out_data, out->step, &libyuv::kAbgrI601Constants,
                                   out->width, out->height);

    return  ret;
}

/** @brief Convert a frame from RGBX8888 to NV12
* @ingroup frame
* @param ini RGBX8888 frame
* @param out NV12 frame
*/
 int uvc_rgbx_to_nv12(uvc_frame_t *in, uvc_frame_t *out) {
    uint8_t *in_data = (uint8_t *) in->data;
    uint8_t *out_data = (uint8_t *) out->data;

    if (in->frame_format != UVC_FRAME_FORMAT_RGBX)
        return UVC_ERROR_INVALID_PARAM;

    if (uvc_ensure_frame_size(out, (in->width * in->height * 3) / 2) < 0)
        return UVC_ERROR_NO_MEM;

    out->width = in->width;
    out->height = in->height;
    out->frame_format = UVC_FRAME_FORMAT_NV12;
    if (out->library_owns_data)
        out->step = in->width;
    out->sequence = in->sequence;
    out->capture_time = in->capture_time;
    out->source = in->source;

    int ret = UVC_SUCCESS;

    ret = libyuv::ABGRToNV12(in_data, in->step, out_data, out->step,
                             out_data + out->width * out->height,
                             out->step, out->width, out->height);

    return  ret;
}

/** @brief Convert a frame from RGBX8888 to NV21
* @ingroup frame
* @param ini RGBX8888 frame
* @param out NV21 frame
*/
 int uvc_rgbx_to_nv21(uvc_frame_t *in, uvc_frame_t *out) {
    uint8_t *in_data = (uint8_t *) in->data;
    uint8_t *out_data = (uint8_t *) out->data;

    if (in->frame_format != UVC_FRAME_FORMAT_RGBX)
        return UVC_ERROR_INVALID_PARAM;

    if (uvc_ensure_frame_size(out, (in->width * in->height * 3) / 2) < 0)
        return UVC_ERROR_NO_MEM;

    out->width = in->width;
    out->height = in->height;
    out->frame_format = UVC_FRAME_FORMAT_NV21;
    if (out->library_owns_data)
        out->step = in->width;
    out->sequence = in->sequence;
    out->capture_time = in->capture_time;
    out->source = in->source;

    int ret = UVC_SUCCESS;

    ret = libyuv::ABGRToNV21(in_data, in->step, out_data, out->step,
                             out_data + out->width * out->height,
                             out->step, out->width, out->height);

    return  ret;
}

/** @brief Convert a frame from RGBX8888 to RGB
* @ingroup frame
* @param ini RGBX8888 frame
* @param out RGB frame
*/
 int uvc_rgbx_to_rgb(uvc_frame_t *in, uvc_frame_t *out) {
    uint8_t *in_data = (uint8_t *) in->data;
    uint8_t *out_data = (uint8_t *) out->data;

    if (in->frame_format != UVC_FRAME_FORMAT_RGBX)
        return UVC_ERROR_INVALID_PARAM;

    if (uvc_ensure_frame_size(out, in->width * in->height * PIXEL_RGB) < 0)
        return UVC_ERROR_NO_MEM;

    out->width = in->width;
    out->height = in->height;
    out->frame_format = UVC_FRAME_FORMAT_RGB;
    if (out->library_owns_data)
        out->step = in->width * PIXEL_RGB;
    out->sequence = in->sequence;
    out->capture_time = in->capture_time;
    out->source = in->source;

    int ret = UVC_SUCCESS;

    ret = libyuv::ABGRToRAW(in_data, in->step, out_data, out->step,
                            out->width, out->height);

    return  ret;
}

/** @brief Convert a frame from RGBX8888 to RGB565
* @ingroup frame
* @param ini RGBX8888 frame
* @param out RGB565 frame
*/
 int uvc_rgbx_to_rgb565(uvc_frame_t *in, uvc_frame_t *out) {
    uint8_t *in_data = (uint8_t *) in->data;
    uint8_t *out_data = (uint8_t *) out->data;

    if (in->frame_format != UVC_FRAME_FORMAT_RGBX)
        return UVC_ERROR_INVALID_PARAM;

    if (uvc_ensure_frame_size(out, in->width * in->height * PIXEL_RGB565) < 0)
        return UVC_ERROR_NO_MEM;

    out->width = in->width;
    out->height = in->height;
    out->frame_format = UVC_FRAME_FORMAT_RGB565;
    if (out->library_owns_data)
        out->step = in->width * PIXEL_RGB565;
    out->sequence = in->sequence;
    out->capture_time = in->capture_time;
    out->source = in->source;

    int ret = UVC_SUCCESS;

    ret = libyuv::ABGRToRGB565(in_data, in->step, out_data, out->step,
                               out->width, out->height);

    return  ret;
}

/** @brief Convert a frame from RGBX8888 to BGR
* @ingroup frame
* @param ini RGBX8888 frame
* @param out BGR frame
*/
 int uvc_rgbx_to_bgr(uvc_frame_t *in, uvc_frame_t *out) {
    uint8_t *in_data = (uint8_t *) in->data;
    uint8_t *out_data = (uint8_t *) out->data;

    if (in->frame_format != UVC_FRAME_FORMAT_RGBX)
        return UVC_ERROR_INVALID_PARAM;

    if (uvc_ensure_frame_size(out, in->width * in->height * PIXEL_BGR) < 0)
        return UVC_ERROR_NO_MEM;

    out->width = in->width;
    out->height = in->height;
    out->frame_format = UVC_FRAME_FORMAT_BGR;
    if (out->library_owns_data)
        out->step = in->width * PIXEL_BGR;
    out->sequence = in->sequence;
    out->capture_time = in->capture_time;
    out->source = in->source;

    int ret = UVC_SUCCESS;

    ret = libyuv::ABGRToRGB24(in_data, in->step, out_data, out->step,
                              out->width, out->height);

    return  ret;
}