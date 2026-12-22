// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.keyboard;

import android.app.Service;
import android.content.Intent;
import android.database.ContentObserver;
import android.hardware.Sensor;
import android.hardware.SensorManager;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.RemoteCallbackList;
import android.os.RemoteException;
import android.provider.Settings;

import com.helluva.accessory.AccessoryState;
import com.helluva.accessory.BacklightState;
import com.helluva.accessory.IAccessoryListener;
import com.helluva.accessory.IKeyboardSettings;

/**
 * The connection to the keyboard page of Settings. It only reads the state and writes the stored
 * settings. The keyboard worker observes these settings and does not need this service. The
 * manifest limits the callers to holders of CONTROL_ACCESSORY.
 */
public final class KeyboardSettingsService extends Service {
    private static final int MAX_LEVEL = 100;
    // All reports go through the main thread, so that a listener gets them in the correct order.
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final RemoteCallbackList<IAccessoryListener> listeners = new RemoteCallbackList<>();
    private final ContentObserver observer = new ContentObserver(handler) {
        @Override public void onChange(boolean self) {
            listeners.broadcast(KeyboardSettingsService::reportSettings);
        }
    };
    private KeyboardStatus status;
    private boolean lightSensor;

    @Override public void onCreate() {
        super.onCreate();
        status = ((PresenceApplication) getApplication()).status;
        SensorManager sensors = getSystemService(SensorManager.class);
        lightSensor = sensors != null && sensors.getDefaultSensor(Sensor.TYPE_LIGHT) != null;
        for (String key : new String[]{KeyboardBacklight.SETTING, KeyboardAutomaticBacklight.AUTO,
                KeyboardAutomaticBacklight.EFFECTIVE}) {
            getContentResolver().registerContentObserver(Settings.Secure.getUriFor(key), false, observer);
        }
        status.setListener(() -> handler.post(() -> listeners.broadcast(this::reportAll)));
    }

    @Override public void onDestroy() {
        status.setListener(null);
        getContentResolver().unregisterContentObserver(observer);
        listeners.kill();
        super.onDestroy();
    }

    @Override public IBinder onBind(Intent intent) { return binder; }

    // The backlight depends on the type of the connected keyboard, so the settings change too.
    private void reportAll(IAccessoryListener listener) {
        KeyboardStatus.Snapshot now = status.get();
        AccessoryState state = new AccessoryState();
        state.connected = now.connected();
        state.firmwareVersion = now.firmware();
        try {
            listener.onStateChanged(state);
        } catch (RemoteException gone) {
            return; // RemoteCallbackList removes it.
        }
        reportSettings(listener);
    }

    private static void reportSettings(IAccessoryListener listener) {
        try {
            listener.onSettingsChanged();
        } catch (RemoteException gone) {
            // RemoteCallbackList removes it.
        }
    }

    private int read(String key, int unset) {
        return Settings.Secure.getInt(getContentResolver(), key, unset);
    }

    private void write(String key, int value) {
        if (!Settings.Secure.putInt(getContentResolver(), key, value)) {
            throw new IllegalStateException("Cannot save the setting");
        }
    }

    private final IKeyboardSettings.Stub binder = new IKeyboardSettings.Stub() {
        @Override public void registerListener(IAccessoryListener listener) {
            if (listeners.register(listener)) handler.post(() -> reportAll(listener));
        }

        @Override public void unregisterListener(IAccessoryListener listener) {
            listeners.unregister(listener);
        }

        @Override public BacklightState getBacklight() {
            KeyboardStatus.Snapshot now = status.get();
            if (!now.backlight()) return null;
            BacklightState state = new BacklightState();
            state.maxLevel = MAX_LEVEL;
            state.automaticSupported = lightSensor;
            state.automatic = lightSensor && read(KeyboardAutomaticBacklight.AUTO, 0) != 0;
            state.level = KeyboardBacklight.reportedLevel(state.automatic, now.connected(),
                    read(KeyboardBacklight.SETTING, -1),
                    read(KeyboardAutomaticBacklight.EFFECTIVE, -1));
            return state;
        }

        @Override public void setBacklightLevel(int level) {
            if (level < 0 || level > MAX_LEVEL) throw new IllegalArgumentException("level");
            write(KeyboardBacklight.SETTING, level);
        }

        @Override public void setAutomaticBacklight(boolean enabled) {
            write(KeyboardAutomaticBacklight.AUTO, enabled ? 1 : 0);
        }
    };
}
