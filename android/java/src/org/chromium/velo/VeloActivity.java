// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import android.app.Activity;
import android.os.Bundle;
import android.util.Log;
import android.view.Gravity;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

/**
 * Minimal "bubble" UI: proves the Java -> JNI -> C++ -> Java round trip before
 * any product features are added. Later stages replace this with real screens.
 */
public class VeloActivity extends Activity implements VeloRuntime.EventListener {
    private static final String TAG = "Velo";

    static {
        System.loadLibrary("velo");
    }

    private VeloRuntime mRuntime;
    private TextView mStatus;

    @Override
    public void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        Log.i(TAG, "VeloActivity.onCreate");
        mRuntime = new VeloRuntime(this);

        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setGravity(Gravity.CENTER);
        layout.setPadding(48, 48, 48, 48);

        Button startButton = new Button(this);
        startButton.setText("Start");
        startButton.setOnClickListener(v -> mRuntime.start());
        layout.addView(startButton);

        Button stopButton = new Button(this);
        stopButton.setText("Stop");
        stopButton.setOnClickListener(v -> mRuntime.stop());
        layout.addView(stopButton);

        Button pingButton = new Button(this);
        pingButton.setText("Ping");
        pingButton.setOnClickListener(v -> appendStatus("ping -> " + mRuntime.ping("hello")));
        layout.addView(pingButton);

        mStatus = new TextView(this);
        mStatus.setText("ready");
        layout.addView(
                mStatus,
                new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT,
                        ViewGroup.LayoutParams.WRAP_CONTENT));

        ScrollView scroll = new ScrollView(this);
        scroll.addView(layout);
        setContentView(scroll);
    }

    @Override
    public void onEvent(final String type, final String payload) {
        // Events are dispatched on the calling thread; marshal to the UI thread.
        runOnUiThread(() -> appendStatus("event: " + type + " " + payload));
    }

    @Override
    protected void onDestroy() {
        if (mRuntime != null) {
            mRuntime.destroy();
            mRuntime = null;
        }
        super.onDestroy();
    }

    private void appendStatus(String line) {
        Log.i(TAG, line);
        mStatus.setText(line + "\n" + mStatus.getText());
    }
}
