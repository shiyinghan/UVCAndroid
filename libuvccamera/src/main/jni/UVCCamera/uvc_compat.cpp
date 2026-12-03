/*
 * uvc_compat.cpp
 *
 * Implementations of the libuvc helpers this JNI layer expects but that
 * libuvc 0.0.9 does not provide (or does not declare publicly).
 */

#include <string.h>
#include <libusb.h>

#include "uvc_compat.h"
#include "libuvc_internal.h"

#ifndef LIBUSB_CONTROL_TRANSFER_TIMEOUT
#define LIBUSB_CONTROL_TRANSFER_TIMEOUT 5000
#endif

/* request types for control transfers (libusb bmRequestType) */
#define UVC_REQ_TYPE_GET 0xa1
#define UVC_REQ_TYPE_SET 0x21

static uint16_t processing_unit_index(uvc_device_handle_t *devh) {
    const uvc_processing_unit_t *pu = uvc_get_processing_units(devh);
    if (!pu) {
        return 0;
    }
    return (uint16_t) ((pu->bUnitID << 8) | devh->info->ctrl_if.bInterfaceNumber);
}

uvc_error_t uvc_get_white_balance_component2(uvc_device_handle_t *devh,
                                             uint32_t *wb_compo,
                                             enum uvc_req_code req_code) {

    uint8_t data[4];
    int ret;

    if (!devh || !wb_compo) {
        return UVC_ERROR_INVALID_PARAM;
    }

    ret = libusb_control_transfer(
            devh->usb_devh,
            UVC_REQ_TYPE_GET, (uint8_t) req_code,
            UVC_PU_WHITE_BALANCE_COMPONENT_CONTROL << 8,
            processing_unit_index(devh),
            data, sizeof(data),
            LIBUSB_CONTROL_TRANSFER_TIMEOUT);

    if (ret == (int) sizeof(data)) {
        *wb_compo = DW_TO_UINT32(data);
        return UVC_SUCCESS;
    }
    return (uvc_error_t) ret;
}

uvc_error_t uvc_set_white_balance_component2(uvc_device_handle_t *devh,
                                             uint32_t wb_compo) {

    uint8_t data[4];
    int ret;

    if (!devh) {
        return UVC_ERROR_INVALID_PARAM;
    }

    INT_TO_DW(wb_compo, data);

    ret = libusb_control_transfer(
            devh->usb_devh,
            UVC_REQ_TYPE_SET, UVC_SET_CUR,
            UVC_PU_WHITE_BALANCE_COMPONENT_CONTROL << 8,
            processing_unit_index(devh),
            data, sizeof(data),
            LIBUSB_CONTROL_TRANSFER_TIMEOUT);

    if (ret == (int) sizeof(data)) {
        return UVC_SUCCESS;
    }
    return (uvc_error_t) ret;
}
