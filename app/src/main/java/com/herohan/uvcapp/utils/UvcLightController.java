package com.herohan.uvcapp.utils;

import android.os.Handler;
import android.os.Looper;
import android.util.Log;

import java.io.DataOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.Locale;
import java.util.concurrent.TimeUnit;

/**
 * 定制手持采集设备的补光灯控制。
 *
 * 通过 {@code /sys/handpic/periph} 写指令：
 * - 开灯：{@code led1} + 3 位反向亮度（000 = 最亮，100 = 最暗），如 {@code led1000} 为 100%
 * - 关灯：{@code led0100}
 *
 * 写入方式：
 * 1. 先用应用自身权限直接写节点（设备通常把节点权限放开为 0666）；
 * 2. 直接写被拒绝时，再通过 {@code su} 申请 root 权限后写入，首次申请会弹出授权窗口。
 */
public final class UvcLightController {

    private static final String TAG = UvcLightController.class.getSimpleName();

    private static final String CONTROL_NODE = "/sys/handpic/periph";

    /** 等待 root 授权并执行写入的超时时间 */
    private static final long ROOT_TIMEOUT_SECONDS = 15;

    private static final Handler MAIN_HANDLER = new Handler(Looper.getMainLooper());

    public interface Callback {
        /** 在主线程回调，success 表示指令已写入 */
        void onResult(boolean success);
    }

    private UvcLightController() {
    }

    /**
     * 控制节点是否存在
     */
    public static boolean isAvailable() {
        return new File(CONTROL_NODE).exists();
    }

    /**
     * 设置补光灯：先直接写，失败则异步申请 root 权限后写入。
     * 可安全地在主线程调用，结果通过 callback 回到主线程。
     *
     * @param on         是否点亮
     * @param brightness 亮度 1..100，仅点亮时生效
     */
    public static void setLight(boolean on, int brightness, Callback callback) {
        final String payload = buildPayload(on, brightness);
        if (writeDirect(payload)) {
            if (callback != null) {
                callback.onResult(true);
            }
            return;
        }
        new Thread(() -> {
            final boolean success = writeWithRoot(payload);
            if (callback != null) {
                MAIN_HANDLER.post(() -> callback.onResult(success));
            }
        }, "uvc-light-root").start();
    }

    /**
     * 仅用应用自身权限写节点，供退出时同步关灯使用（不弹 root 授权）
     *
     * @return 指令是否写入成功
     */
    public static boolean setLightDirect(boolean on, int brightness) {
        return writeDirect(buildPayload(on, brightness));
    }

    private static String buildPayload(boolean on, int brightness) {
        if (!on) {
            return "led0100";
        }
        final int inverted = 100 - Math.max(1, Math.min(100, brightness));
        return String.format(Locale.US, "led1%03d", inverted);
    }

    private static boolean writeDirect(String payload) {
        try (FileOutputStream out = new FileOutputStream(CONTROL_NODE)) {
            out.write(payload.getBytes());
            return true;
        } catch (IOException | SecurityException e) {
            Log.w(TAG, "writeDirect: failed to write " + payload, e);
            return false;
        }
    }

    /**
     * 通过 su 申请 root 权限后写入，首次调用会触发系统的授权提示
     */
    private static boolean writeWithRoot(String payload) {
        Process process = null;
        try {
            process = Runtime.getRuntime().exec("su");
            DataOutputStream stdin = new DataOutputStream(process.getOutputStream());
            stdin.writeBytes("printf '%s' " + payload + " > " + CONTROL_NODE + "\n");
            stdin.writeBytes("exit\n");
            stdin.flush();
            if (!process.waitFor(ROOT_TIMEOUT_SECONDS, TimeUnit.SECONDS)) {
                Log.w(TAG, "writeWithRoot: timeout waiting for root");
                return false;
            }
            final int exitCode = process.exitValue();
            Log.d(TAG, "writeWithRoot: exit=" + exitCode + " payload=" + payload);
            return exitCode == 0;
        } catch (IOException | InterruptedException e) {
            Log.w(TAG, "writeWithRoot: failed", e);
            Thread.currentThread().interrupt();
            return false;
        } finally {
            if (process != null) {
                process.destroy();
            }
        }
    }
}
