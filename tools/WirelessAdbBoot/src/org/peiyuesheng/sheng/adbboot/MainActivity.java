// SPDX-License-Identifier: Apache-2.0
package org.peiyuesheng.sheng.adbboot;

import android.Manifest;
import android.app.Activity;
import android.app.job.JobScheduler;
import android.content.pm.PackageManager;
import android.os.Bundle;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

public final class MainActivity extends Activity {
    private TextView status;

    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        if (!EnableJob.prefs(this).getBoolean("initialized", false)) {
            EnableJob.prefs(this).edit().putBoolean("initialized", true)
                    .putBoolean("enabled", true).commit();
            EnableJob.schedule(this);
        }
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        int pad = (int) (24 * getResources().getDisplayMetrics().density);
        layout.setPadding(pad, pad, pad, pad);
        TextView title = new TextView(this);
        title.setText("Restore wireless debugging at boot"); title.setTextSize(24);
        layout.addView(title);
        status = new TextView(this); status.setTextSize(16); layout.addView(status);
        Button enable = new Button(this); enable.setText("Enable boot restore");
        enable.setOnClickListener(v -> {
            EnableJob.prefs(this).edit().putBoolean("enabled", true)
                    .remove("completed_boot").remove("attempt_boot").remove("attempts").commit();
            EnableJob.schedule(this); refresh();
        });
        layout.addView(enable);
        Button disable = new Button(this); disable.setText("Disable boot restore");
        disable.setOnClickListener(v -> {
            EnableJob.prefs(this).edit().putBoolean("enabled", false).commit();
            getSystemService(JobScheduler.class).cancel(EnableJob.JOB); refresh();
        });
        layout.addView(disable); setContentView(layout); refresh();
    }

    private void refresh() {
        boolean granted = checkSelfPermission(Manifest.permission.WRITE_SECURE_SETTINGS)
                == PackageManager.PERMISSION_GRANTED;
        status.setText("Boot restore: " + (EnableJob.prefs(this).getBoolean("enabled", false) ? "Enabled" : "Disabled")
                + "\nSystem settings permission: " + (granted ? "Granted" : "Waiting for authorization from a computer")
                + "\nWireless debugging resumes on trusted Wi-Fi networks using existing pairings."
                + "\nWireless debugging is restored once per boot. If you turn it off afterward, it stays off.");
    }
}
