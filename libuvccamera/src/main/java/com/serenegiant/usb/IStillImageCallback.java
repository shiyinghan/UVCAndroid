/*
 *  UVCCamera
 *  library and sample to access to UVC web camera on non-rooted Android device
 *
 * Copyright (c) 2014-2017 saki t_saki@serenegiant.com
 *
 *  Licensed under the Apache License, Version 2.0 (the "License");
 *  you may not use this file except in compliance with the License.
 *  You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 *   Unless required by applicable law or agreed to in writing, software
 *   distributed under the License is distributed on an "AS IS" BASIS,
 *   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *   See the License for the specific language governing permissions and
 *   limitations under the License.
 *
 *  All files in the folder are under this Apache License, Version 2.0.
 *  Files in the libjpeg-turbo, libusb, libuvc, rapidjson folder
 *  may have a different license, see the respective files.
 */

package com.serenegiant.usb;

/**
 * Callback interface for UVCCamera class
 * You can use this callback interface with UVCCamera#setStillImageCallback
 * to receive still image data triggered by UVCCamera#triggerStillImage
 */
public interface IStillImageCallback {

    /** frame format is unknown */
    int FORMAT_UNKNOWN = 0;
    /** YUYV/YUV2/YUV422, 2 bytes per pixel */
    int FORMAT_YUYV = 3;
    /** UYVY, 2 bytes per pixel */
    int FORMAT_UYVY = 4;
    /** RGB565, 2 bytes per pixel */
    int FORMAT_RGB565 = 5;
    /** RGB, 3 bytes per pixel */
    int FORMAT_RGB = 6;
    /** BGR, 3 bytes per pixel */
    int FORMAT_BGR = 7;
    /** RGBX, 4 bytes per pixel */
    int FORMAT_RGBX = 8;
    /** Motion-JPEG */
    int FORMAT_MJPEG = 9;
    /** Greyscale, 1 byte per pixel */
    int FORMAT_GRAY8 = 11;
    /** Greyscale, 2 bytes per pixel */
    int FORMAT_GRAY16 = 12;
    /** YUV420SP, NV12 */
    int FORMAT_NV12 = 19;
    /** YUV420SP, NV21 */
    int FORMAT_NV21 = 20;

    /** the camera does not support uvc method 2 still image capture */
    int ERROR_NOT_SUPPORTED = -12;
    /** the still image could not be negotiated with the camera */
    int ERROR_INVALID_MODE = -51;
    /** the trigger was accepted but no still image arrived in time */
    int ERROR_TIMEOUT = -100;

    /**
     * This method is called from native library via JNI on a dedicated native thread
     * when a still image frame is received from the UVC device.
     * <p>
     * The implementation should return as soon as possible, because it is called on
     * the preview thread. Do any decoding or file access on another thread.
     *
     * @param data   still image data as received from the device
     * @param width  width of the still image in pixels
     * @param height height of the still image in pixels
     * @param format frame format of the still image, one of {@link #FORMAT_UNKNOWN},
     *               {@link #FORMAT_YUYV}, {@link #FORMAT_UYVY}, {@link #FORMAT_NV12},
     *               {@link #FORMAT_NV21}, {@link #FORMAT_BGR} and so on
     */
    void onStillImage(byte[] data, int width, int height, int format);

    /**
     * This method is called when the still image request failed, for example because
     * the camera does not support method 2 still image capture or no still image was
     * received in time.
     *
     * @param error one of {@link #ERROR_NOT_SUPPORTED}, {@link #ERROR_INVALID_MODE},
     *              {@link #ERROR_TIMEOUT} or a negative libuvc error code
     */
    default void onStillImageError(int error) {
    }
}
