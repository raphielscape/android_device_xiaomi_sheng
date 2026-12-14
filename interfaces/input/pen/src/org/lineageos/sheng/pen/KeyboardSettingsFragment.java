// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.pen;

import android.content.ActivityNotFoundException;
import android.content.ContentResolver;
import android.content.Intent;
import android.database.ContentObserver;
import android.hardware.Sensor;
import android.hardware.SensorManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.widget.Toast;
import androidx.preference.Preference;
import com.android.settingslib.widget.SettingsBasePreferenceFragment;
import androidx.preference.SwitchPreferenceCompat;
import com.android.settingslib.widget.SliderPreference;

/** Keyboard page. Only settings are written; the keyboard service owns keyboard I/O. */
public final class KeyboardSettingsFragment extends SettingsBasePreferenceFragment {
    private static final String LEVEL = "sheng_keyboard_backlight_percent";
    private static final String AUTO = "sheng_keyboard_backlight_auto";
    private static final String EFFECTIVE = "sheng_keyboard_backlight_effective_percent";
    private final Handler handler = new Handler(Looper.getMainLooper());
    // A rejected pointer request changes no setting and fires no observer; re-read later.
    private final Runnable verify = this::refresh;
    private final ContentObserver observer = new ContentObserver(handler) {
        @Override public void onChange(boolean self) { refresh(); }
    };
    private SwitchPreferenceCompat automatic, natural;
    private SliderPreference level, speed;

    @Override public void onCreatePreferences(Bundle state, String rootKey) {
        setPreferencesFromResource(R.xml.keyboard_settings, rootKey);
        automatic = findPreference("auto");
        level = findPreference("level");
        speed = findPreference("speed");
        natural = findPreference("natural");
        SensorManager sensors = requireContext().getSystemService(SensorManager.class);
        boolean hasLight = sensors != null && sensors.getDefaultSensor(Sensor.TYPE_LIGHT) != null;
        automatic.setEnabled(hasLight);
        if (!hasLight) automatic.setSummary(R.string.keyboard_auto_unavailable);
        automatic.setOnPreferenceChangeListener((p, value) -> {
            write(AUTO, Boolean.TRUE.equals(value) ? 1 : 0);
            handler.post(this::refresh);
            return true;
        });
        // SliderPreference reports touch drags when they end, and key or accessibility steps at
        // once, so every input method saves.
        level.setOnPreferenceChangeListener((p, value) -> {
            write(LEVEL, (Integer) value);
            handler.post(this::refresh);
            return true;
        });
        speed.setOnPreferenceChangeListener((p, value) -> {
            request("speed", (Integer) value);
            speed.setSummary(getString(R.string.keyboard_pointer_speed_value, (Integer) value));
            return true;
        });
        natural.setOnPreferenceChangeListener((p, value) -> {
            request("natural", Boolean.TRUE.equals(value) ? 1 : 0);
            return true;
        });
        findPreference("system").setOnPreferenceClickListener(p -> {
            // Keep layouts and accessibility in the system's authoritative page.
            Intent intent = new Intent(Settings.ACTION_HARD_KEYBOARD_SETTINGS);
            intent.setPackage("com.android.settings");
            try {
                startActivity(intent);
            } catch (ActivityNotFoundException | SecurityException error) {
                Toast.makeText(requireContext(), R.string.accessories_keyboard_unavailable,
                        Toast.LENGTH_SHORT).show();
            }
            return true;
        });
    }

    @Override public void onStart() {
        super.onStart();
        ContentResolver resolver = requireContext().getContentResolver();
        for (String key : new String[]{LEVEL, AUTO, EFFECTIVE})
            resolver.registerContentObserver(Settings.Secure.getUriFor(key), false, observer);
        resolver.registerContentObserver(
                Settings.System.getUriFor(Settings.System.TOUCHPAD_POINTER_SPEED), false, observer);
        resolver.registerContentObserver(
                Settings.System.getUriFor(Settings.System.TOUCHPAD_NATURAL_SCROLLING), false, observer);
        refresh();
    }

    @Override public void onStop() {
        handler.removeCallbacks(verify);
        requireContext().getContentResolver().unregisterContentObserver(observer);
        super.onStop();
    }

    private void refresh() {
        if (!isAdded()) return;
        ContentResolver resolver = requireContext().getContentResolver();
        boolean auto = Settings.Secure.getInt(resolver, AUTO, 0) != 0;
        int manual = Settings.Secure.getInt(resolver, LEVEL, -1);
        // In automatic mode the slider shows the level last sent to the keyboard and is locked.
        int displayed = auto ? Settings.Secure.getInt(resolver, EFFECTIVE, -1) : manual;
        automatic.setChecked(auto);
        level.setEnabled(!auto);
        level.setValue(Math.max(0, Math.min(100, displayed)));
        level.setSummary(displayed >= 0 ? getString(R.string.keyboard_level, displayed)
                : auto ? getString(R.string.keyboard_auto) : getString(R.string.keyboard_level_unset));
        // InputSettings uses USER_CURRENT (-2), which needs cross-user permission even for user 0.
        // These controls belong to this user, so use its resolver.
        int pointer = Settings.System.getInt(resolver, Settings.System.TOUCHPAD_POINTER_SPEED, 0);
        speed.setValue(Math.max(-7, Math.min(7, pointer)));
        speed.setSummary(getString(R.string.keyboard_pointer_speed_value, pointer));
        natural.setChecked(Settings.System.getInt(resolver,
                Settings.System.TOUCHPAD_NATURAL_SCROLLING, 1) == 1);
    }

    private void write(String key, int value) {
        try {
            if (Settings.Secure.putInt(requireContext().getContentResolver(), key, value)) return;
        } catch (SecurityException unavailable) {
            // Report failure; never pretend the hardware applied it.
        }
        Toast.makeText(requireContext(), R.string.keyboard_write_failed, Toast.LENGTH_LONG).show();
    }

    private void request(String control, int value) {
        try {
            requireContext().sendBroadcast(new Intent("org.lineageos.sheng.keyboard.SET_POINTER")
                    .setPackage("org.lineageos.sheng.keyboard")
                    .putExtra("control", control).putExtra("value", value),
                    android.Manifest.permission.WRITE_SECURE_SETTINGS);
        } catch (SecurityException | IllegalArgumentException error) {
            Toast.makeText(requireContext(), R.string.keyboard_write_failed, Toast.LENGTH_LONG).show();
            handler.post(this::refresh);
            return;
        }
        // Displayed values come from the System observer, never a presumed ACK. Keep the
        // requested value until it reports, and re-read in case it never does.
        handler.removeCallbacks(verify);
        handler.postDelayed(verify, 1000);
    }
}
