package com.herohan.uvcapp.activity;

import android.Manifest;
import android.content.Intent;
import android.content.res.ColorStateList;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.ImageFormat;
import android.graphics.Matrix;
import android.graphics.Rect;
import android.graphics.SurfaceTexture;
import android.graphics.YuvImage;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbManager;
import android.os.Build;
import android.os.Bundle;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.appcompat.app.AppCompatActivity;

import com.google.gson.Gson;
import com.herohan.uvcapp.ImageCapture;
import com.herohan.uvcapp.VideoCapture;
import com.herohan.uvcapp.utils.MediaStoreUtil;
import com.hjq.permissions.XXPermissions;
import com.serenegiant.opengl.renderer.MirrorMode;
import com.herohan.uvcapp.CameraHelper;
import com.herohan.uvcapp.ICameraHelper;
import com.serenegiant.usb.IButtonCallback;
import com.serenegiant.usb.IStillImageCallback;
import com.serenegiant.usb.Size;
import com.serenegiant.usb.UVCControl;
import com.serenegiant.usb.USBMonitor;
import com.serenegiant.utils.UriHelper;
import com.herohan.uvcapp.R;
import com.herohan.uvcapp.databinding.ActivityMainBinding;
import com.herohan.uvcapp.fragment.CameraControlsDialogFragment;
import com.herohan.uvcapp.fragment.DeviceListDialogFragment;
import com.herohan.uvcapp.fragment.VideoFormatDialogFragment;
import com.herohan.uvcapp.utils.SaveHelper;
import com.herohan.uvcapp.utils.UvcLightController;

import android.os.SystemClock;
import android.provider.MediaStore;
import android.text.TextUtils;
import android.util.Log;
import android.view.Menu;
import android.view.MenuItem;
import android.view.TextureView;
import android.view.View;
import android.widget.ImageView;
import android.widget.Toast;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.text.DecimalFormat;
import java.util.ArrayDeque;
import java.util.Collections;
import java.util.List;
import java.util.Timer;
import java.util.TimerTask;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public class MainActivity extends AppCompatActivity {

    private static final String TAG = MainActivity.class.getSimpleName();
    private static final boolean DEBUG = true;

    private ActivityMainBinding mBinding;

    private static final int QUARTER_SECOND = 250;
    private static final int HALF_SECOND = 500;
    private static final int ONE_SECOND = 1000;

    private static final int DEFAULT_WIDTH = 640;
    private static final int DEFAULT_HEIGHT = 480;

    /**
     * jpeg quality used when the app has to encode the image itself, the still images
     * delivered as jpeg by the camera are saved as they are
     */
    private static final int JPEG_QUALITY = 90;

    /**
     * Camera preview width
     */
    private int mPreviewWidth = DEFAULT_WIDTH;
    /**
     * Camera preview height
     */
    private int mPreviewHeight = DEFAULT_HEIGHT;

    /**
     * 预览旋转角度，打开相机时会按相机上报的 Roll 自动校正，之后可由用户手动再旋转
     */
    private int mPreviewRotation = 0;

    /**
     * 预览当前的镜像状态。RendererHolder.setMirrorMode 是异或语义，这里同步跟踪，
     * 标记才能和实际显示的镜像保持一致
     */
    private int mMirrorMode = MirrorMode.MIRROR_NORMAL;

    private ICameraHelper mCameraHelper;

    private UsbDevice mUsbDevice;
    private final ICameraHelper.StateCallback mStateCallback = new MyCameraHelperCallback();

    private long mRecordStartTime = 0;
    private Timer mRecordTimer = null;
    private DecimalFormat mDecimalFormat;

    private boolean mIsRecording = false;
    private boolean mIsCameraConnected = false;
    /** 补光灯当前是否点亮 */
    private boolean mLightOn = false;

    /** 调试用：遍历全部预览档位的标记文件（位于 App 私有目录），存在时启动遍历 */
    private static final String SWEEP_FLAG_FILE = "uvc_sweep";
    /** 调试用：记录已完成的档位数量，设备重启后从下一个档位继续 */
    private static final String SWEEP_PROGRESS_FILE = "uvc_sweep_progress";

    private CameraControlsDialogFragment mControlsDialog;
    private DeviceListDialogFragment mDeviceListDialog;
    private VideoFormatDialogFragment mFormatDialog;

    /**
     * used to decode and save still images off the native preview thread
     */
    private final ExecutorService mStillImageExecutor = Executors.newSingleThreadExecutor();

    /**
     * The device answers still image requests in trigger order, so the pending
     * requests are kept in the same order and every image is saved to the file
     * of its own request.
     */
    private final ArrayDeque<File> mPendingStillImages = new ArrayDeque<>();

    private final IStillImageCallback mStillImageCallback = new IStillImageCallback() {
        @Override
        public void onStillImage(byte[] data, int width, int height, int format) {
            if (DEBUG)
                Log.d(TAG, "onStillImage: " + width + "x" + height + " format=" + format + " " + data.length + " bytes");
            final File file = pollPendingStillImage();
            if (file == null) {
                Log.w(TAG, "onStillImage: no pending request");
                return;
            }
            // this is called on the native preview thread, decode and save on a worker thread
            mStillImageExecutor.execute(() -> saveStillImage(file, data, width, height, format));
        }

        @Override
        public void onStillImageError(int error) {
            Log.w(TAG, "onStillImageError: " + error);
            pollPendingStillImage();
            runOnUiThread(() -> Toast.makeText(MainActivity.this,
                    getString(R.string.still_image_failed, error), Toast.LENGTH_SHORT).show());
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        mBinding = ActivityMainBinding.inflate(getLayoutInflater());
        setContentView(mBinding.getRoot());

        setSupportActionBar(mBinding.toolbar);

        checkCameraHelper();

        setListeners();

        syncLightOffOnStart();
    }

    /**
     * 补光灯节点只写不读，无法回读真实状态，启动时统一写关：
     * 避免上次异常退出（被杀/强制停止）遗留点亮的灯与按钮显示的“关”不一致
     */
    private void syncLightOffOnStart() {
        if (!UvcLightController.isAvailable()) {
            return;
        }
        UvcLightController.setLightDirect(false, 0);
        mLightOn = false;
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);

        if (intent != null && UsbManager.ACTION_USB_DEVICE_ATTACHED.equals(intent.getAction())) {
            if (!mIsCameraConnected) {
                mUsbDevice = intent.getParcelableExtra(UsbManager.EXTRA_DEVICE);
                selectDevice(mUsbDevice);
            }
        }
    }

    @Override
    protected void onStart() {
        super.onStart();

        initPreviewView();
    }

    @Override
    protected void onStop() {
        super.onStop();
        if (mIsRecording) {
            toggleVideoRecord(false);
        }
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        if (mLightOn && isFinishing()) {
            // 退出时只做一次同步尝试，避免等待 root 授权阻塞销毁流程
            UvcLightController.setLightDirect(false, 0);
            mLightOn = false;
        }
        mStillImageExecutor.shutdownNow();
        clearCameraHelper();
    }

    @Override
    public boolean onCreateOptionsMenu(Menu menu) {
        // Inflate the menu; this adds items to the action bar if it is present.
        getMenuInflater().inflate(R.menu.menu_main, menu);
        return true;
    }

    @Override
    public boolean onOptionsItemSelected(MenuItem item) {
        // Handle action bar item clicks here. The action bar will
        // automatically handle clicks on the Home/Up button, so long
        // as you specify a parent activity in AndroidManifest.xml.
        int id = item.getItemId();

        //noinspection SimplifiableIfStatement
        if (id == R.id.action_control) {
            showCameraControlsDialog();
        } else if (id == R.id.action_device) {
            showDeviceListDialog();
        } else if (id == R.id.action_safely_eject) {
            safelyEject();
        } else if (id == R.id.action_settings) {
        } else if (id == R.id.action_video_format) {
            showVideoFormatDialog();
        } else if (id == R.id.action_rotate_90_CW) {
            rotateBy(90);
        } else if (id == R.id.action_rotate_90_CCW) {
            rotateBy(-90);
        } else if (id == R.id.action_flip_horizontally) {
            flipHorizontally();
        } else if (id == R.id.action_flip_vertically) {
            flipVertically();
        }

        return true;
    }

    @Override
    public boolean onPrepareOptionsMenu(Menu menu) {
        if (mIsCameraConnected) {
            menu.findItem(R.id.action_control).setVisible(true);
            menu.findItem(R.id.action_safely_eject).setVisible(true);
            menu.findItem(R.id.action_video_format).setVisible(true);
            menu.findItem(R.id.action_rotate_90_CW).setVisible(true);
            menu.findItem(R.id.action_rotate_90_CCW).setVisible(true);
            menu.findItem(R.id.action_flip_horizontally).setVisible(true);
            menu.findItem(R.id.action_flip_vertically).setVisible(true);
        } else {
            menu.findItem(R.id.action_control).setVisible(false);
            menu.findItem(R.id.action_safely_eject).setVisible(false);
            menu.findItem(R.id.action_video_format).setVisible(false);
            menu.findItem(R.id.action_rotate_90_CW).setVisible(false);
            menu.findItem(R.id.action_rotate_90_CCW).setVisible(false);
            menu.findItem(R.id.action_flip_horizontally).setVisible(false);
            menu.findItem(R.id.action_flip_vertically).setVisible(false);
        }
        return super.onPrepareOptionsMenu(menu);
    }

    private void setListeners() {
        mBinding.fabPicture.setOnClickListener(v -> {
            requestStoragePermission(false, this::takePicture);
        });

        mBinding.fabVideo.setOnClickListener(v -> {
            // audio is recorded together with the video
            requestStoragePermission(true, () -> toggleVideoRecord(!mIsRecording));
        });
        mBinding.fabGallery.setOnClickListener(v -> {
            startActivity(new Intent(Intent.ACTION_VIEW, MediaStore.Images.Media.EXTERNAL_CONTENT_URI));
        });
        mBinding.fabPicture2.setOnClickListener(v -> {
            requestStoragePermission(false, this::takeStillImage);
        });
        mBinding.fabLight.setOnClickListener(v -> toggleLight());
    }

    /**
     * 补光灯挂在定制手持设备的 /sys/handpic/periph 上，与相机出流无关
     */
    private void toggleLight() {
        if (!UvcLightController.isAvailable()) {
            Toast.makeText(this, R.string.light_not_available, Toast.LENGTH_SHORT).show();
            return;
        }
        final boolean on = !mLightOn;
        // 直接写被拒绝时会申请 root 权限，期间禁用按钮防重复点击
        mBinding.fabLight.setEnabled(false);
        UvcLightController.setLight(on, 100, success -> {
            mBinding.fabLight.setEnabled(true);
            if (!success) {
                Toast.makeText(this, R.string.light_control_failed, Toast.LENGTH_SHORT).show();
                return;
            }
            mLightOn = on;
            mBinding.fabLight.setImageResource(
                    on ? R.drawable.ic_action_light_on : R.drawable.ic_action_light);
            mBinding.fabLight.setContentDescription(
                    getString(on ? R.string.fab_light_on : R.string.fab_light_off));
        });
    }

    /**
     * The public Pictures/Movies directories are written with plain files, which needs
     * WRITE_EXTERNAL_STORAGE before Android 10 and MANAGE_EXTERNAL_STORAGE from Android 10
     * on. XXPermissions refuses to request both storage permissions in one request.
     *
     * @param withAudio also request RECORD_AUDIO, used when recording a video
     * @param action    started when the permission request is answered
     */
    private void requestStoragePermission(boolean withAudio, Runnable action) {
        final String storagePermission;
        if (Build.VERSION.SDK_INT <= Build.VERSION_CODES.P) {
            storagePermission = Manifest.permission.WRITE_EXTERNAL_STORAGE;
        } else {
            storagePermission = Manifest.permission.MANAGE_EXTERNAL_STORAGE;
        }
        final XXPermissions request = XXPermissions.with(this)
                .permission(storagePermission);
        if (withAudio) {
            request.permission(Manifest.permission.RECORD_AUDIO);
        }
        request.request((permissions, all) -> action.run());
    }

    private void takeStillImage() {
        final File file = MediaStoreUtil.createMediaFile(this,
                MediaStoreUtil.dateFileName("Still", "jpg"));
        if (DEBUG) Log.d(TAG, "takeStillImage: " + file.getAbsolutePath());

        synchronized (mPendingStillImages) {
            mPendingStillImages.add(file);
        }
        mCameraHelper.setStillImageCallback(mStillImageCallback);
        mCameraHelper.triggerStillImage();
    }

    private File pollPendingStillImage() {
        synchronized (mPendingStillImages) {
            return mPendingStillImages.poll();
        }
    }

    private void saveStillImage(final File file, final byte[] data,
                                final int width, final int height, final int format) {
        if (data == null || data.length == 0) {
            return;
        }
        try {
            if (format == IStillImageCallback.FORMAT_MJPEG) {
                if (!isCompleteJpeg(data)) {
                    /* the camera sometimes ends a still frame without EOF, the jpeg is cut */
                    Log.w(TAG, "saveStillImage: incomplete jpeg, " + data.length + " bytes");
                    runOnUiThread(() -> Toast.makeText(MainActivity.this,
                            getString(R.string.still_image_incomplete), Toast.LENGTH_SHORT).show());
                    return;
                }
                // some cameras commit a jpeg still image, the frame is rotated to match the preview
                writeRotatedJpeg(data, file);
            } else {
                if (width <= 0 || height <= 0) {
                    return;
                }
                final YuvImage yuvImage = toYuvImage(data, width, height, format);
                if (yuvImage == null) {
                    Log.e(TAG, "saveStillImage: unsupported format " + format);
                    runOnUiThread(() -> Toast.makeText(MainActivity.this,
                            getString(R.string.still_image_unsupported_format, format), Toast.LENGTH_SHORT).show());
                    return;
                }
                try (ByteArrayOutputStream out = new ByteArrayOutputStream()) {
                    yuvImage.compressToJpeg(new Rect(0, 0, width, height), JPEG_QUALITY, out);
                    writeRotatedJpeg(out.toByteArray(), file);
                }
            }
            runOnUiThread(() -> {
                Toast.makeText(MainActivity.this,
                        getString(R.string.still_image_saved, file.getAbsolutePath()), Toast.LENGTH_SHORT).show();
                try {
                    MediaStoreUtil.saveMediaStore(MainActivity.this, file, (path, uri) -> {
                    });
                } catch (final Exception e) {
                    Log.e(TAG, "saveMediaStore:", e);
                }
            });
        } catch (final Exception e) {
            Log.e(TAG, "saveStillImage:", e);
        }
    }

    /**
     * 静止图像按当前预览旋转角度处理后写入文件，默认不旋转即原样保存
     */
    private void writeRotatedJpeg(@NonNull byte[] jpegData, @NonNull File file) throws IOException {
        final Bitmap source = BitmapFactory.decodeByteArray(jpegData, 0, jpegData.length);
        if (source == null) {
            throw new IOException("failed to decode still image");
        }
        final int rotation = ((mPreviewRotation % 360) + 360) % 360;
        Bitmap target = source;
        if (rotation != 0) {
            final Matrix matrix = new Matrix();
            matrix.postRotate(rotation);
            target = Bitmap.createBitmap(source, 0, 0,
                    source.getWidth(), source.getHeight(), matrix, true);
            if (target != source) {
                source.recycle();
            }
        }
        try (FileOutputStream fos = new FileOutputStream(file)) {
            if (!target.compress(Bitmap.CompressFormat.JPEG, JPEG_QUALITY, fos)) {
                throw new IOException("failed to encode still image");
            }
        } finally {
            target.recycle();
        }
    }

    /**
     * convert the raw still image to the YuvImage format that matches it,
     * returns null when the format can not be handled here
     */
    private static YuvImage toYuvImage(byte[] data, int width, int height, int format) {
        switch (format) {
            case IStillImageCallback.FORMAT_YUYV:
                return new YuvImage(data, ImageFormat.YUY2, width, height, null);
            case IStillImageCallback.FORMAT_UYVY:
                return new YuvImage(uyvyToYuyv(data), ImageFormat.YUY2, width, height, null);
            case IStillImageCallback.FORMAT_NV21:
                return new YuvImage(data, ImageFormat.NV21, width, height, null);
            default:
                return null;
        }
    }

    /**
     * a jpeg still image is only complete when it starts with SOI and ends with EOI,
     * a frame that ends without EOF from the camera is truncated
     */
    private static boolean isCompleteJpeg(byte[] data) {
        if (data.length < 4) {
            return false;
        }
        if ((data[0] & 0xFF) != 0xFF || (data[1] & 0xFF) != 0xD8) {
            return false;
        }
        // allow a few bytes of padding after the EOI marker
        for (int i = data.length - 2; i >= Math.max(0, data.length - 8); i--) {
            if ((data[i] & 0xFF) == 0xFF && (data[i + 1] & 0xFF) == 0xD9) {
                return true;
            }
        }
        return false;
    }

    private static byte[] uyvyToYuyv(byte[] data) {
        final byte[] out = new byte[data.length];
        for (int i = 0; i + 1 < data.length; i += 2) {
            out[i] = data[i + 1];
            out[i + 1] = data[i];
        }
        return out;
    }

    private void showCameraControlsDialog() {
        if (mControlsDialog == null) {
            mControlsDialog = new CameraControlsDialogFragment(mCameraHelper);
        }
        // When DialogFragment is not showing
        if (!mControlsDialog.isAdded()) {
            mControlsDialog.show(getSupportFragmentManager(), "camera_controls");
        }
    }

    private void showDeviceListDialog() {
        if (mDeviceListDialog != null && mDeviceListDialog.isAdded()) {
            return;
        }

        mDeviceListDialog = new DeviceListDialogFragment(mCameraHelper, mIsCameraConnected ? mUsbDevice : null);
        mDeviceListDialog.setOnDeviceItemSelectListener(usbDevice -> {
            if (mIsCameraConnected) {
                mCameraHelper.closeCamera();
            }
            mUsbDevice = usbDevice;
            selectDevice(mUsbDevice);
        });

        mDeviceListDialog.show(getSupportFragmentManager(), "device_list");
    }

    private void showVideoFormatDialog() {
        if (mFormatDialog != null && mFormatDialog.isAdded()) {
            return;
        }

        mFormatDialog = new VideoFormatDialogFragment(mCameraHelper.getSupportedFormatList(), mCameraHelper.getPreviewSize());
        mFormatDialog.setOnVideoFormatSelectListener(size -> {
            if (mIsCameraConnected && !mCameraHelper.isRecording()) {
                mCameraHelper.stopPreview();
                mCameraHelper.setPreviewSize(size);
                mCameraHelper.startPreview();
                resizePreviewView(size);
                // save selected preview size
                setSavedPreviewSize(size);
            }
        });

        mFormatDialog.show(getSupportFragmentManager(), "video_format");
    }

    private void closeAllDialogFragment() {
        if (mControlsDialog != null && mControlsDialog.isAdded()) {
            mControlsDialog.dismiss();
        }
        if (mDeviceListDialog != null && mDeviceListDialog.isAdded()) {
            mDeviceListDialog.dismiss();
        }
        if (mFormatDialog != null && mFormatDialog.isAdded()) {
            mFormatDialog.dismiss();
        }
    }

    private void safelyEject() {
        if (mCameraHelper != null) {
            mCameraHelper.closeCamera();
        }
    }

    /**
     * 打开相机时按相机上报的 Roll 自动校正预览方向：
     * 相机滚转角为 roll 时，预览反向旋转 -roll 使画面回正。
     * 相机不支持 Roll 控制时保持当前旋转不变。
     */
    private void applyAutoRotation() {
        if (mCameraHelper == null) {
            return;
        }
        UVCControl control = mCameraHelper.getUVCControl();
        if (control == null || !control.isRollAbsoluteEnable()) {
            if (DEBUG) {
                Log.d(TAG, "applyAutoRotation: roll control not supported");
            }
            return;
        }

        int roll = control.getRollAbsolute();
        mPreviewRotation = normalizeRotation(-roll);
        if (DEBUG) {
            Log.d(TAG, "applyAutoRotation: roll=" + roll + ", rotation=" + mPreviewRotation);
        }

        mCameraHelper.setPreviewConfig(
                mCameraHelper.getPreviewConfig().setRotation(mPreviewRotation));
        updatePreviewAspectRatio();
        updateDirectionMark();
    }

    /**
     * 归一到 [0, 360)，并取最近的 90° 整倍数，避免非直角旋转导致预览宽高比异常
     */
    private static int normalizeRotation(int degrees) {
        int normalized = ((degrees % 360) + 360) % 360;
        return (Math.round(normalized / 90f) * 90) % 360;
    }

    private void rotateBy(int angle) {
        mPreviewRotation += angle;
        mPreviewRotation %= 360;
        if (mPreviewRotation < 0) {
            mPreviewRotation += 360;
        }

        if (mCameraHelper != null) {
            // setPreviewConfig 会同时应用配置里的镜像（RendererHolder 按异或处理），
            // 所以旋转时也要按同样的规则更新镜像状态
            applyMirrorMode(mCameraHelper.getPreviewConfig().getMirror());
            mCameraHelper.setPreviewConfig(
                    mCameraHelper.getPreviewConfig().setRotation(mPreviewRotation));
        }
        updatePreviewAspectRatio();
        updateDirectionMark();
    }

    private void flipHorizontally() {
        if (mCameraHelper != null) {
            mCameraHelper.setPreviewConfig(
                    mCameraHelper.getPreviewConfig().setMirror(MirrorMode.MIRROR_HORIZONTAL));
            applyMirrorMode(MirrorMode.MIRROR_HORIZONTAL);
        }
        updateDirectionMark();
    }

    private void flipVertically() {
        if (mCameraHelper != null) {
            mCameraHelper.setPreviewConfig(
                    mCameraHelper.getPreviewConfig().setMirror(MirrorMode.MIRROR_VERTICAL));
            applyMirrorMode(MirrorMode.MIRROR_VERTICAL);
        }
        updateDirectionMark();
    }

    /**
     * RendererHolder.setMirrorMode 的语义是：传 MIRROR_NORMAL 复位，其它值按位异或
     */
    private void applyMirrorMode(int mode) {
        if (mode == MirrorMode.MIRROR_NORMAL) {
            mMirrorMode = MirrorMode.MIRROR_NORMAL;
        } else {
            mMirrorMode ^= mode;
        }
    }

    /**
     * 手型标记固定在相机原始画面的右上角，食指朝向和左右/上下镜像跟随预览变化，
     * 用来表示当前画面的方向以及是否翻转
     */
    private void updateDirectionMark() {
        final ImageView mark = mBinding.ivDirectionMark;
        mark.setRotation(mPreviewRotation);
        mark.setScaleX((mMirrorMode & MirrorMode.MIRROR_HORIZONTAL) != 0 ? -1f : 1f);
        mark.setScaleY((mMirrorMode & MirrorMode.MIRROR_VERTICAL) != 0 ? -1f : 1f);
    }

    private void checkCameraHelper() {
        if (!mIsCameraConnected) {
            clearCameraHelper();
        }
        initCameraHelper();
    }

    private void initCameraHelper() {
        if (mCameraHelper == null) {
            mCameraHelper = new CameraHelper();
            mCameraHelper.setStateCallback(mStateCallback);
            mMirrorMode = MirrorMode.MIRROR_NORMAL;

            setCustomImageCaptureConfig();
            setCustomVideoCaptureConfig();
            // 打开相机时会带上这份配置，预览和拍照一起生效
            mCameraHelper.setPreviewConfig(
                    mCameraHelper.getPreviewConfig().setRotation(mPreviewRotation));
        }
    }

    private void clearCameraHelper() {
        if (DEBUG) Log.v(TAG, "clearCameraHelper:");
        if (mCameraHelper != null) {
            mCameraHelper.release();
            mCameraHelper = null;
        }
        synchronized (mPendingStillImages) {
            mPendingStillImages.clear();
        }
    }

    private void initPreviewView() {
        updatePreviewAspectRatio();
        mBinding.viewMainPreview.setSurfaceTextureListener(new TextureView.SurfaceTextureListener() {
            @Override
            public void onSurfaceTextureAvailable(@NonNull SurfaceTexture surface, int width, int height) {
                if (mCameraHelper != null) {
                    mCameraHelper.addSurface(surface, false);
                }
            }

            @Override
            public void onSurfaceTextureSizeChanged(@NonNull SurfaceTexture surface, int width, int height) {
            }

            @Override
            public boolean onSurfaceTextureDestroyed(@NonNull SurfaceTexture surface) {
                if (mCameraHelper != null) {
                    mCameraHelper.removeSurface(surface);
                }
                return false;
            }

            @Override
            public void onSurfaceTextureUpdated(@NonNull SurfaceTexture surface) {

            }
        });
    }


    public void attachNewDevice(UsbDevice device) {
        if (mUsbDevice == null) {
            mUsbDevice = device;

            selectDevice(device);
        }
    }

    /**
     * In Android9+, connected to the UVC CAMERA, CAMERA permission is required
     *
     * @param device
     */
    protected void selectDevice(UsbDevice device) {
        if (DEBUG) Log.v(TAG, "selectDevice:device=" + device.getDeviceName());

        XXPermissions.with(this)
                .permission(Manifest.permission.CAMERA)
                .request((permissions, all) -> {
                    mIsCameraConnected = false;
                    updateUIControls();

                    if (mCameraHelper != null) {
                        // 通过UsbDevice对象，尝试获取设备权限
                        mCameraHelper.selectDevice(device);
                    }
                });
    }

    /**
     * 调试用：依次切换到相机支持的每个分辨率/帧率档位，每档停留 8 秒。
     * 实际帧率由原生预览线程打印的 UVC_FPS 日志统计，这里只负责切档与打点。
     * 已完成的档位数量写入进度文件，设备重启后再次启动时从下一个档位继续。
     */
    private void startProfileSweep() {
        final List<Size> sizes = mCameraHelper.getSupportedSizeList();
        if (sizes == null || sizes.isEmpty()) {
            Log.w(TAG, "PROFILE_SWEEP no supported size");
            return;
        }
        final java.util.ArrayList<Size> tiers = new java.util.ArrayList<>();
        for (Size size : sizes) {
            final List<Integer> fpsList = (size.fpsList == null || size.fpsList.isEmpty())
                    ? Collections.singletonList(size.fps) : size.fpsList;
            for (int fps : fpsList) {
                tiers.add(new Size(size.type, size.width, size.height, fps, size.fpsList));
            }
        }
        new Thread(() -> {
            try {
                // 等待首帧预览稳定
                Thread.sleep(3000);
                final int total = tiers.size();
                int index = Math.min(readSweepProgress(), total);
                Log.i(TAG, "PROFILE_SWEEP resume=" + index + " total=" + total);
                for (; index < total; index++) {
                    final Size tier = tiers.get(index);
                    Log.i(TAG, "PROFILE_BEGIN index=" + (index + 1)
                            + " size=" + tier.width + "x" + tier.height
                            + " fps=" + tier.fps + " type=" + tier.type);
                    mCameraHelper.stopPreview();
                    Thread.sleep(2000);
                    mCameraHelper.setPreviewSize(tier);
                    Thread.sleep(2000);
                    mCameraHelper.startPreview();
                    Thread.sleep(8000);
                    writeSweepProgress(index + 1);
                    Log.i(TAG, "PROFILE_END index=" + (index + 1));
                }
                Log.i(TAG, "PROFILE_SWEEP_DONE");
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                Log.w(TAG, "PROFILE_SWEEP interrupted", e);
            }
        }, "profile-sweep").start();
    }

    private int readSweepProgress() {
        try (java.io.FileInputStream in =
                     new java.io.FileInputStream(new File(getFilesDir(), SWEEP_PROGRESS_FILE))) {
            final byte[] buf = new byte[16];
            final int len = in.read(buf);
            if (len <= 0) {
                return 0;
            }
            return Integer.parseInt(new String(buf, 0, len).trim());
        } catch (Exception e) {
            return 0;
        }
    }

    private void writeSweepProgress(int completed) {
        try (FileOutputStream out =
                     new FileOutputStream(new File(getFilesDir(), SWEEP_PROGRESS_FILE))) {
            out.write(String.valueOf(completed).getBytes());
        } catch (IOException e) {
            Log.w(TAG, "writeSweepProgress", e);
        }
    }

    private class MyCameraHelperCallback implements ICameraHelper.StateCallback {
        @Override
        public void onAttach(UsbDevice device) {
            if (DEBUG) Log.v(TAG, "onAttach:device=" + device.getDeviceName());

            attachNewDevice(device);
        }

        /**
         * After obtaining USB device permissions, connect the USB camera
         */
        @Override
        public void onDeviceOpen(UsbDevice device, boolean isFirstOpen) {
            if (DEBUG) Log.v(TAG, "onDeviceOpen:device=" + device.getDeviceName());

            mCameraHelper.openCamera(getSavedPreviewSize());

            mCameraHelper.setButtonCallback(new IButtonCallback() {
                @Override
                public void onButton(int button, int state) {
                    Toast.makeText(MainActivity.this, getString(R.string.camera_button_event, button, state),
                            Toast.LENGTH_SHORT).show();
                }
            });
        }

        @Override
        public void onCameraOpen(UsbDevice device) {
            if (DEBUG) Log.v(TAG, "onCameraOpen:device=" + device.getDeviceName());
            // 先按相机上报的 Roll 自动校正预览方向，再启动预览
            applyAutoRotation();
            mCameraHelper.startPreview();

            // After connecting to the camera, you can get preview size of the camera
            Size size = mCameraHelper.getPreviewSize();
            if (size != null) {
                resizePreviewView(size);
            }

            if (mBinding.viewMainPreview.getSurfaceTexture() != null) {
                mCameraHelper.addSurface(mBinding.viewMainPreview.getSurfaceTexture(), false);
            }

            mIsCameraConnected = true;
            updateUIControls();

            if (new File(getFilesDir(), SWEEP_FLAG_FILE).exists()) {
                startProfileSweep();
            }
        }

        @Override
        public void onCameraClose(UsbDevice device) {
            if (DEBUG) Log.v(TAG, "onCameraClose:device=" + device.getDeviceName());

            if (mIsRecording) {
                toggleVideoRecord(false);
            }

            if (mCameraHelper != null && mBinding.viewMainPreview.getSurfaceTexture() != null) {
                mCameraHelper.removeSurface(mBinding.viewMainPreview.getSurfaceTexture());
            }

            mIsCameraConnected = false;
            updateUIControls();

            closeAllDialogFragment();
        }

        @Override
        public void onDeviceClose(UsbDevice device) {
            if (DEBUG) Log.v(TAG, "onDeviceClose:device=" + device.getDeviceName());
        }

        @Override
        public void onDetach(UsbDevice device) {
            if (DEBUG) Log.v(TAG, "onDetach:device=" + device.getDeviceName());

            if (device.equals(mUsbDevice)) {
                mUsbDevice = null;
            }
        }

        @Override
        public void onCancel(UsbDevice device) {
            if (DEBUG) Log.v(TAG, "onCancel:device=" + device.getDeviceName());

            if (device.equals(mUsbDevice)) {
                mUsbDevice = null;
            }
        }
    }

    private void resizePreviewView(Size size) {
        // Update the preview size
        mPreviewWidth = size.width;
        mPreviewHeight = size.height;
        // Set the aspect ratio of TextureView to match the aspect ratio of the camera
        updatePreviewAspectRatio();
    }

    /**
     * 预览旋转 90/270 度后画面的宽高互换，视图宽高比要跟着换，
     * 否则竖屏下仍按取流方向的横图比例布局，旋转后画面两侧会留黑
     */
    private void updatePreviewAspectRatio() {
        final int rotation = ((mPreviewRotation % 360) + 360) % 360;
        if (rotation == 90 || rotation == 270) {
            mBinding.viewMainPreview.setAspectRatio(mPreviewHeight, mPreviewWidth);
        } else {
            mBinding.viewMainPreview.setAspectRatio(mPreviewWidth, mPreviewHeight);
        }
    }

    private void updateUIControls() {
        runOnUiThread(() -> {
            if (mIsCameraConnected) {
                mBinding.viewMainPreview.setVisibility(View.VISIBLE);
                mBinding.layoutDirectionMarks.setVisibility(View.VISIBLE);
                // 等预览布局完成后再按实际尺寸摆放图标
                mBinding.layoutDirectionMarks.post(this::updateDirectionMark);
                mBinding.tvConnectUSBCameraTip.setVisibility(View.GONE);

                mBinding.fabPicture2.setVisibility(View.VISIBLE);
                mBinding.fabPicture.setVisibility(View.VISIBLE);
                mBinding.fabVideo.setVisibility(View.VISIBLE);

                // Update record button
                int colorId = R.color.WHITE;
                if (mIsRecording) {
                    colorId = R.color.RED;
                }
                ColorStateList colorStateList = ColorStateList.valueOf(getResources().getColor(colorId));
                mBinding.fabVideo.setSupportImageTintList(colorStateList);

            } else {
                mBinding.viewMainPreview.setVisibility(View.GONE);
                mBinding.layoutDirectionMarks.setVisibility(View.GONE);
                mBinding.tvConnectUSBCameraTip.setVisibility(View.VISIBLE);

                mBinding.fabPicture2.setVisibility(View.GONE);
                mBinding.fabPicture.setVisibility(View.GONE);
                mBinding.fabVideo.setVisibility(View.GONE);

                mBinding.tvVideoRecordTime.setVisibility(View.GONE);
            }
            invalidateOptionsMenu();
        });
    }

    private Size getSavedPreviewSize() {
        String key = getString(R.string.saved_preview_size) + USBMonitor.getProductKey(mUsbDevice);
        String sizeStr = getPreferences(MODE_PRIVATE).getString(key, null);
        if (TextUtils.isEmpty(sizeStr)) {
            return null;
        }
        Gson gson = new Gson();
        return gson.fromJson(sizeStr, Size.class);
    }

    private void setSavedPreviewSize(Size size) {
        String key = getString(R.string.saved_preview_size) + USBMonitor.getProductKey(mUsbDevice);
        Gson gson = new Gson();
        String json = gson.toJson(size);
        getPreferences(MODE_PRIVATE)
                .edit()
                .putString(key, json)
                .apply();
    }

    private void setCustomImageCaptureConfig() {
//        mCameraHelper.setImageCaptureConfig(
//                mCameraHelper.getImageCaptureConfig().setCaptureMode(ImageCapture.CAPTURE_MODE_MAXIMIZE_QUALITY));
        mCameraHelper.setImageCaptureConfig(
                mCameraHelper.getImageCaptureConfig()
                        .setJpegCompressionQuality(JPEG_QUALITY)
        );
    }

    public void takePicture() {
        if (mIsRecording) {
            return;
        }

        try {
            File file = new File(SaveHelper.getSavePhotoPath());
            ImageCapture.OutputFileOptions options =
                    new ImageCapture.OutputFileOptions.Builder(file).build();
            mCameraHelper.takePicture(options, new ImageCapture.OnImageCaptureCallback() {
                @Override
                public void onImageSaved(@NonNull ImageCapture.OutputFileResults outputFileResults) {
                    Toast.makeText(MainActivity.this,
                            getString(R.string.media_saved,
                                    UriHelper.getPath(MainActivity.this, outputFileResults.getSavedUri())),
                            Toast.LENGTH_SHORT).show();
                    MediaStoreUtil.saveMediaStore(MainActivity.this, file.getAbsoluteFile(), (path, uri) -> {
                    });
                }

                @Override
                public void onError(int imageCaptureError, @NonNull String message, @Nullable Throwable cause) {
                    Toast.makeText(MainActivity.this, message, Toast.LENGTH_SHORT).show();
                }
            });
        } catch (Exception e) {
            Log.e(TAG, e.getLocalizedMessage(), e);
        }
    }

    public void toggleVideoRecord(boolean isRecording) {
        try {
            if (isRecording) {
                if (mIsCameraConnected && mCameraHelper != null && !mCameraHelper.isRecording()) {
                    startRecord();
                }
            } else {
                if (mIsCameraConnected && mCameraHelper != null && mCameraHelper.isRecording()) {
                    stopRecord();
                }

                stopRecordTimer();
            }
        } catch (Exception e) {
            Log.e(TAG, e.getLocalizedMessage(), e);
            stopRecordTimer();
        }

        mIsRecording = isRecording;

        updateUIControls();
    }

    private void setCustomVideoCaptureConfig() {
        mCameraHelper.setVideoCaptureConfig(
                mCameraHelper.getVideoCaptureConfig()
//                        .setAudioCaptureEnable(false)
                        .setBitRate((int) (1024 * 1024 * 25 * 0.25))
                        .setVideoFrameRate(25)
                        .setIFrameInterval(1));
    }

    private void startRecord() {
        File file = new File(SaveHelper.getSaveVideoPath());
        VideoCapture.OutputFileOptions options =
                new VideoCapture.OutputFileOptions.Builder(file).build();
        mCameraHelper.startRecording(options, new VideoCapture.OnVideoCaptureCallback() {
            @Override
            public void onStart() {
                startRecordTimer();
            }

            @Override
            public void onVideoSaved(@NonNull VideoCapture.OutputFileResults outputFileResults) {
                toggleVideoRecord(false);

                Toast.makeText(
                        MainActivity.this,
                        getString(R.string.media_saved,
                                UriHelper.getPath(MainActivity.this, outputFileResults.getSavedUri())),
                        Toast.LENGTH_SHORT).show();
                MediaStoreUtil.saveMediaStore(MainActivity.this, file.getAbsoluteFile(), (path, uri) -> {
                });
            }

            @Override
            public void onError(int videoCaptureError, @NonNull String message, @Nullable Throwable cause) {
                toggleVideoRecord(false);

                Toast.makeText(MainActivity.this, message, Toast.LENGTH_LONG).show();
            }
        });
    }

    private void stopRecord() {
        mCameraHelper.stopRecording();
    }

    private void startRecordTimer() {
        runOnUiThread(() -> mBinding.tvVideoRecordTime.setVisibility(View.VISIBLE));

        // Set “00:00:00” to record time TextView
        setVideoRecordTimeText(formatTime(0));

        // Start Record Timer
        mRecordStartTime = SystemClock.elapsedRealtime();
        mRecordTimer = new Timer();
        //The timer is refreshed every quarter second
        mRecordTimer.scheduleAtFixedRate(new TimerTask() {
            @Override
            public void run() {
                long recordTime = (SystemClock.elapsedRealtime() - mRecordStartTime) / 1000;
                if (recordTime > 0) {
                    setVideoRecordTimeText(formatTime(recordTime));
                }
            }
        }, QUARTER_SECOND, QUARTER_SECOND);
    }

    private void stopRecordTimer() {
        runOnUiThread(() -> mBinding.tvVideoRecordTime.setVisibility(View.GONE));

        // Stop Record Timer
        mRecordStartTime = 0;
        if (mRecordTimer != null) {
            mRecordTimer.cancel();
            mRecordTimer = null;
        }
        // Set “00:00:00” to record time TextView
        setVideoRecordTimeText(formatTime(0));
    }

    private void setVideoRecordTimeText(String timeText) {
        runOnUiThread(() -> {
            mBinding.tvVideoRecordTime.setText(timeText);
        });
    }

    /**
     * 将秒转化为 HH:mm:ss 的格式
     *
     * @param time 秒
     * @return
     */
    private String formatTime(long time) {
        if (mDecimalFormat == null) {
            mDecimalFormat = new DecimalFormat("00");
        }
        String hh = mDecimalFormat.format(time / 3600);
        String mm = mDecimalFormat.format(time % 3600 / 60);
        String ss = mDecimalFormat.format(time % 60);
        return hh + ":" + mm + ":" + ss;
    }
}