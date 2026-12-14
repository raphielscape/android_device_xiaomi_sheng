// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.keyboard;

import android.app.ActionBar;
import android.app.Activity;
import android.database.ContentObserver;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.view.MenuItem;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;

/** Device settings page for the keyboard light; uses the system wallpaper palette. */
public final class KeyboardBacklightActivity extends Activity {
    private static final String AUTO = "sheng_keyboard_backlight_auto";
    private static final String EFFECTIVE = "sheng_keyboard_backlight_effective_percent";
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable apply = this::applyPending;
    private int saved = -1;
    private int pending = -1;
    private SeekBar slider;
    private TextView value;
    private Switch automatic;
    private boolean refreshing;
    // The keyboard service and the accessory page also change these values.
    private final ContentObserver observer = new ContentObserver(handler) {
        @Override public void onChange(boolean self) { refresh(); }
    };

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        // The accessory app's keyboard page is the full page (backlight and touchpad). Use it,
        // and keep this page only as a fallback when that app is missing.
        try {
            startActivity(new android.content.Intent().setClassName("org.lineageos.sheng.pen",
                    "org.lineageos.sheng.pen.KeyboardSettingsActivity"));
            finish();
            return;
        } catch (android.content.ActivityNotFoundException | SecurityException missing) {
            // Fall through to the built-in page.
        }
        ActionBar bar = getActionBar();
        if (bar != null) bar.setDisplayHomeAsUpEnabled(true);
        ScrollView scroll = new ScrollView(this);
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setPaddingRelative(dp(24), dp(24), dp(24), dp(24));
        scroll.addView(layout);
        value = new TextView(this);
        value.setTextAppearance(android.R.style.TextAppearance_Material_Title);
        layout.addView(value);
        slider = new SeekBar(this);
        slider.setContentDescription(getString(R.string.sheng_keyboard_backlight_title));
        slider.setMax(100);
        slider.setMinimumHeight(dp(56));
        slider.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar bar, int progress, boolean fromUser) {
                if (!fromUser) return;
                showValue(progress);
                pending = progress;
                handler.removeCallbacks(apply);
                handler.postDelayed(apply, 150);
            }
            @Override public void onStartTrackingTouch(SeekBar bar) {}
            @Override public void onStopTrackingTouch(SeekBar bar) { applyPending(); }
        });
        layout.addView(slider);
        automatic = new Switch(this);
        automatic.setText(R.string.sheng_keyboard_backlight_auto);
        automatic.setMinimumHeight(dp(56));
        automatic.setOnCheckedChangeListener((button, enabled) -> {
            if (refreshing) return;
            applyPending();
            try {
                if (Settings.Secure.putInt(getContentResolver(), AUTO, enabled ? 1 : 0)) {
                    refresh();
                    return;
                }
            } catch (SecurityException ignored) {
                // Restore the displayed value below.
            }
            Toast.makeText(this, R.string.sheng_keyboard_backlight_failed, Toast.LENGTH_LONG).show();
            refresh();
        });
        layout.addView(automatic);
        TextView hint = new TextView(this);
        hint.setTextAppearance(android.R.style.TextAppearance_Material_Body1);
        hint.setText(R.string.sheng_keyboard_backlight_hint);
        layout.addView(hint);
        setContentView(scroll);
    }

    @Override public boolean onOptionsItemSelected(MenuItem item) {
        if (item.getItemId() == android.R.id.home) {
            finish();
            return true;
        }
        return super.onOptionsItemSelected(item);
    }

    @Override protected void onResume() {
        super.onResume();
        for (String key : new String[]{KeyboardBacklight.SETTING, AUTO, EFFECTIVE}) {
            getContentResolver().registerContentObserver(Settings.Secure.getUriFor(key), false, observer);
        }
        refresh();
    }

    @Override protected void onPause() {
        applyPending();
        getContentResolver().unregisterContentObserver(observer);
        super.onPause();
    }

    // Same rules as the accessory page: in automatic mode the slider shows the level last
    // sent to the keyboard and cannot be moved.
    private void refresh() {
        if (pending >= 0 || slider.isPressed()) return;
        refreshing = true;
        try {
            boolean auto = Settings.Secure.getInt(getContentResolver(), AUTO, 0) != 0;
            saved = Settings.Secure.getInt(getContentResolver(), KeyboardBacklight.SETTING, -1);
            int displayed = auto ? Settings.Secure.getInt(getContentResolver(), EFFECTIVE, -1) : saved;
            automatic.setChecked(auto);
            slider.setEnabled(!auto);
            slider.setProgress(Math.max(0, Math.min(displayed, 100)));
            if (auto && displayed < 0) value.setText(R.string.sheng_keyboard_backlight_auto_state);
            else showValue(displayed);
        } finally {
            refreshing = false;
        }
    }

    private void applyPending() {
        handler.removeCallbacks(apply);
        int percent = pending;
        pending = -1;
        if (percent < 0 || percent == saved) return;
        try {
            if (Settings.Secure.putInt(getContentResolver(), KeyboardBacklight.SETTING, percent)) {
                saved = percent;
                return;
            }
        } catch (SecurityException ignored) {
            // Restore the displayed value if the provider rejects the update.
        }
        slider.setProgress(Math.max(0, Math.min(saved, 100)));
        showValue(saved);
        Toast.makeText(this, R.string.sheng_keyboard_backlight_failed, Toast.LENGTH_LONG).show();
    }

    private void showValue(int percent) {
        if (percent < 0) value.setText(R.string.sheng_keyboard_backlight_unset);
        else if (percent == 0) value.setText(R.string.sheng_keyboard_backlight_off);
        else value.setText(getString(R.string.sheng_keyboard_backlight_value, percent));
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }
}

