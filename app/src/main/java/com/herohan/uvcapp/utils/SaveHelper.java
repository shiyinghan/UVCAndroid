package com.herohan.uvcapp.utils;

import android.net.Uri;
import android.os.Environment;

import com.serenegiant.utils.UVCUtils;
import com.herohan.uvcapp.R;

import java.io.File;
import java.util.Date;

public class SaveHelper {

    public static String BaseStoragePath = null;
    public static String BasePhotoStoragePath = null;
    public static String BaseVideoStoragePath = null;

    public static void checkBaseStoragePath() {
        if (BasePhotoStoragePath == null) {
            BasePhotoStoragePath = getPublicStoragePath(Environment.DIRECTORY_PICTURES);
        }
        if (BaseVideoStoragePath == null) {
            BaseVideoStoragePath = getPublicStoragePath(Environment.DIRECTORY_MOVIES);
        }
        // kept for compatibility, photos and videos use different directories now
        BaseStoragePath = BasePhotoStoragePath;
    }

    private static String getPublicStoragePath(String directory) {
        String basePath = Environment.getExternalStoragePublicDirectory(directory).getAbsolutePath();
        return basePath + File.separator + UVCUtils.getApplication().getPackageName();
    }

    public static String getSavePhotoPath() {
        checkBaseStoragePath();

        String parentPath = BasePhotoStoragePath + File.separator + TimeFormatter.format_yyyyMMdd(new Date()) + File.separator + "photo";
        File folder = new File(parentPath);
        if (!folder.exists()) {
            folder.mkdirs();
        }
        return parentPath + File.separator + TimeFormatter.format_yyyy_MM_dd_HH_mm_ss(new Date()) + ".jpg";
    }

    public static Uri getSavePhotoUri() {
        return Uri.fromFile(new File(getSavePhotoPath()));
    }

    public static String getSaveVideoPath() {
        checkBaseStoragePath();

        String parentPath = BaseVideoStoragePath + File.separator + TimeFormatter.format_yyyyMMdd(new Date()) + File.separator + "video";
        File folder = new File(parentPath);
        if (!folder.exists()) {
            folder.mkdirs();
        }
        return parentPath + File.separator + TimeFormatter.format_yyyy_MM_dd_HH_mm_ss(new Date()) + ".mp4";
    }

    public static Uri getSaveVideoUri() {
        return Uri.fromFile(new File(getSaveVideoPath()));
    }

}
