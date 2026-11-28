package com.herohan.uvcdemo;

import android.Manifest;
import android.content.Intent;
import android.os.Build;
import android.os.Bundle;
import android.view.View;
import android.widget.Button;

import androidx.appcompat.app.AppCompatActivity;

import com.hjq.permissions.XXPermissions;

import java.util.ArrayList;
import java.util.List;

public class EntryActivity extends AppCompatActivity implements View.OnClickListener {

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.activity_entry);

        initListeners();
    }

    private void initListeners() {
        Button btnBasicPreview = findViewById(R.id.btnBasicPreview);
        btnBasicPreview.setOnClickListener(this);
        Button btnCustomPreview = findViewById(R.id.btnCustomPreview);
        btnCustomPreview.setOnClickListener(this);
        Button btnMultiPreview = findViewById(R.id.btnMultiPreview);
        btnMultiPreview.setOnClickListener(this);
        Button btnMultiCamera = findViewById(R.id.btnMultiCamera);
        btnMultiCamera.setOnClickListener(this);
        Button btnMultiCameraNew = findViewById(R.id.btnMultiCameraNew);
        btnMultiCameraNew.setOnClickListener(this);
        Button btnTakePicture = findViewById(R.id.btnTakePicture);
        btnTakePicture.setOnClickListener(this);
        Button btnRecordVideo = findViewById(R.id.btnRecordVideo);
        btnRecordVideo.setOnClickListener(this);
        Button btnSetFrameCallback = findViewById(R.id.btnSetFrameCallback);
        btnSetFrameCallback.setOnClickListener(this);
    }

    @Override
    public void onClick(View v) {

        List<String> needPermissions = new ArrayList<>();
        needPermissions.add(Manifest.permission.CAMERA);
        // the public Pictures/Movies directories are written with plain files, which needs
        // WRITE_EXTERNAL_STORAGE before Android 10 and MANAGE_EXTERNAL_STORAGE from Android 10
        // on, both can not be requested at the same time
        final String storagePermission = Build.VERSION.SDK_INT <= Build.VERSION_CODES.P
                ? Manifest.permission.WRITE_EXTERNAL_STORAGE
                : Manifest.permission.MANAGE_EXTERNAL_STORAGE;
        if (v.getId() == R.id.btnTakePicture) {
            needPermissions.add(storagePermission);
        } else if (v.getId() == R.id.btnRecordVideo) {
            needPermissions.add(storagePermission);
            needPermissions.add(Manifest.permission.RECORD_AUDIO);
        }

        XXPermissions.with(this)
                .permission(needPermissions)
                .request((permissions, all) -> {
                    if (!all) {
                        return;
                    }

                    if (v.getId() == R.id.btnBasicPreview) {
                        startActivity(new Intent(this, BasicPreviewActivity.class));
                    } else if (v.getId() == R.id.btnCustomPreview) {
                        startActivity(new Intent(this, CustomPreviewActivity.class));
                    } else if (v.getId() == R.id.btnMultiPreview) {
                        startActivity(new Intent(this, MultiPreviewActivity.class));
                    } else if (v.getId() == R.id.btnMultiCamera) {
                        startActivity(new Intent(this, MultiCameraActivity.class));
                    } else if (v.getId() == R.id.btnMultiCameraNew) {
                        startActivity(new Intent(this, MultiCameraNewActivity.class));
                    } else if (v.getId() == R.id.btnTakePicture) {
                        startActivity(new Intent(this, TakePictureActivity.class));
                    } else if (v.getId() == R.id.btnRecordVideo) {
                        startActivity(new Intent(this, RecordVideoActivity.class));
                    } else if (v.getId() == R.id.btnSetFrameCallback) {
                        startActivity(new Intent(this, SetFrameCallbackActivity.class));
                    }

                });

    }
}