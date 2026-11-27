package com.serenegiant.usb;

/**
 * EndoCam: frame counters kept by the native preview since the process started.
 * Lost frames are either broken (USB packets lost on the way, dropped instead of shown)
 * or overflowed (the phone did not keep up and the queue was full).
 */
public final class FrameStats {
    static {
        System.loadLibrary("jpeg-turbo212");
        System.loadLibrary("usb1.0");
        System.loadLibrary("uvc");
        System.loadLibrary("UVCCamera");
    }

    private FrameStats() {
    }

    /** {whole frames passed to the preview, broken frames dropped, frames dropped because the queue was full} */
    public static native long[] counters();
}
