// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.stylus;

import android.app.Service;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothManager;
import android.content.ComponentName;
import android.content.Intent;
import android.os.Binder;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.IBinder;
import android.os.RemoteCallbackList;
import android.os.RemoteException;
import android.os.UserHandle;
import android.util.Log;
import com.helluva.accessory.AccessoryState;
import com.helluva.accessory.IAccessoryListener;
import com.helluva.accessory.IPenSettings;
import com.helluva.accessory.PenGestureSetting;
import com.helluva.accessory.PenMenuItem;
import com.helluva.accessory.PenSettings;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashSet;
import java.util.List;
import org.lineageos.sheng.pen.charge.ChargeStatus;
import org.lineageos.sheng.pen.controls.PenAppOverrides;
import org.lineageos.sheng.pen.controls.PenControls;
import org.lineageos.sheng.pen.controls.PenControls.Action;
import org.lineageos.sheng.pen.controls.PenControlsSettings;
import org.lineageos.sheng.pen.controls.PenMenuEntry;

/**
 * The connection to the pen page of Settings. It stores the settings and reports the state. The pen
 * reads the settings itself, so it does not need this service. The manifest has the permission
 * check, and Settings binds only while its page is visible.
 */
public final class PenSettingsService extends Service {
    private static final String TAG = "ShengPenSettings";
    private static final long SAMPLE_MS = 1000;

    private final RemoteCallbackList<IAccessoryListener> listeners = new RemoteCallbackList<>();
    private final Runnable sampleTask = this::sample;
    private HandlerThread thread;
    private Handler worker;
    private BluetoothAdapter bluetooth;
    /** The model for the page. A disconnected pen keeps its settings on the page. */
    private volatile PenModel model;

    // Only the worker uses these fields.
    private AccessoryState state;
    private PenInformationReader reader;
    private String readAddress, firmware;
    private int readLevel = AccessoryState.LEVEL_UNKNOWN;

    @Override public void onCreate() {
        super.onCreate();
        BluetoothManager manager = getSystemService(BluetoothManager.class);
        bluetooth = manager == null ? null : manager.getAdapter();
        thread = new HandlerThread(TAG);
        thread.start();
        worker = new Handler(thread.getLooper());
    }

    @Override public IBinder onBind(Intent intent) { return binder; }

    @Override public void onDestroy() {
        listeners.kill();
        worker.removeCallbacksAndMessages(null);
        worker.post(this::stopReader);
        thread.quitSafely();
        super.onDestroy();
    }

    private final IPenSettings.Stub binder = new IPenSettings.Stub() {
        @Override public void registerListener(IAccessoryListener listener) {
            listeners.register(listener);
            // The page shows the charge itself, so the charging card stays away.
            PenPopupVisibility.setVisible(listener.asBinder(), true);
            worker.post(() -> {
                state = null; // The next sample reports the state also to the new listener.
                sample();
            });
        }

        @Override public void unregisterListener(IAccessoryListener listener) {
            listeners.unregister(listener);
            PenPopupVisibility.setVisible(listener.asBinder(), false);
        }

        @Override public PenSettings getSettings() {
            return asService(user -> read(user));
        }

        @Override public void setGestureAction(int gesture, int action) {
            write(PenCapabilities.setting(currentModel(), gesture).key(),
                    PenCapabilities.action(action).name());
        }

        @Override public void setSqueezeLevel(int level) {
            writeLevel(PenControls.SENSITIVITY, level, PenControls.MAX_SENSITIVITY);
        }

        @Override public void setVibrationLevel(int level) {
            writeLevel(PenControls.VIBRATION, level, PenControls.MAX_VIBRATION);
        }

        @Override public void setMenu(PenMenuItem[] items) {
            List<PenMenuEntry> entries = new ArrayList<>();
            for (PenMenuItem item : items) {
                entries.add(item.getTag() == PenMenuItem.app
                        ? PenMenuEntry.application(item.getApp().flattenToString())
                        : PenMenuEntry.operation(PenCapabilities.action(item.getAction())));
            }
            write(PenControls.MENU, PenMenuEntry.write(entries));
        }

        @Override public void setKeyApps(String[] packages) {
            List<String> names = Arrays.asList(packages);
            String value = PenAppOverrides.write(names);
            if (!PenAppOverrides.read(value).equals(new HashSet<>(names)))
                throw new IllegalArgumentException("Not a package name");
            write(PenControls.APP_OVERRIDES, value);
        }
    };

    private interface UserCall<T> { T run(int user); }

    /** Runs the call with the identity of this app, for the user of the caller. */
    private static <T> T asService(UserCall<T> call) {
        int user = UserHandle.getCallingUserId();
        long identity = Binder.clearCallingIdentity();
        try { return call.run(user); } finally { Binder.restoreCallingIdentity(identity); }
    }

    private void writeLevel(String key, int level, int maximum) {
        if (!PenCapabilities.hasLevels(currentModel()) || level < 0 || level > maximum)
            throw new IllegalArgumentException("Unsupported level " + level);
        write(key, Integer.toString(level));
    }

    private void write(String key, String value) {
        if (!asService(user -> PenControlsSettings.write(this, key, value, user)))
            throw new IllegalStateException("The setting was not stored");
        worker.post(() -> notifyListeners(IAccessoryListener::onSettingsChanged));
    }

    private PenSettings read(int user) {
        PenModel current = currentModel();
        PenSettings result = new PenSettings();
        if (current == null) return result;
        List<PenGestureSetting> gestures = new ArrayList<>();
        for (PenCapabilities.Item item : PenCapabilities.gestures(current)) {
            PenGestureSetting setting = new PenGestureSetting();
            setting.gesture = item.gesture;
            if (item.setting == null) {
                setting.action = item.fixedAction;
            } else {
                setting.action = PenCapabilities.value(
                        PenControlsSettings.action(this, item.setting, user));
                setting.supportedActions = PenCapabilities.gestureActions();
            }
            gestures.add(setting);
        }
        result.gestures = gestures.toArray(new PenGestureSetting[0]);
        if (PenCapabilities.hasLevels(current)) {
            result.maxSqueezeLevel = PenControls.MAX_SENSITIVITY;
            result.squeezeLevel = PenControlsSettings.sensitivity(this, user);
            result.maxVibrationLevel = PenControls.MAX_VIBRATION;
            result.vibrationLevel = PenControlsSettings.vibration(this, user);
        }
        result.maxMenuItems = PenMenuEntry.MAX_ITEMS;
        result.supportedMenuActions = PenCapabilities.menuActions();
        PenMenuEntry[] menu =
                PenMenuEntry.read(PenControlsSettings.read(this, PenControls.MENU, user));
        result.menu = new PenMenuItem[menu.length];
        for (int i = 0; i < menu.length; i++) {
            Action action = menu[i].action;
            result.menu[i] = action != null ? PenMenuItem.action(PenCapabilities.value(action))
                    : PenMenuItem.app(ComponentName.unflattenFromString(menu[i].component));
        }
        result.appKeysSupported = true;
        result.keyApps = PenAppOverrides
                .read(PenControlsSettings.read(this, PenControls.APP_OVERRIDES, user))
                .toArray(new String[0]);
        return result;
    }

    /** The first call can come before the first sample. */
    private PenModel currentModel() {
        PenModel current = model;
        if (current != null) return current;
        return asService(user -> {
            BluetoothDevice pen = findPen();
            return pen == null ? null : model(pen);
        });
    }

    private static PenModel model(BluetoothDevice device) {
        String name = device.getName();
        // PenGattSession refuses a pen whose name does not agree with its product ID.
        if ("Xiaomi Focus Pen Pro".equals(name)) return PenModel.PRO;
        return "Xiaomi Focus Pen".equals(name) ? PenModel.FOCUS : null;
    }

    /** The connected pen, or else a paired one. */
    private BluetoothDevice findPen() {
        BluetoothDevice paired = null;
        if (bluetooth == null || !bluetooth.isEnabled()) return null;
        for (BluetoothDevice device : bluetooth.getBondedDevices()) {
            if (model(device) == null) continue;
            if (device.isConnected()) return device;
            paired = device;
        }
        return paired;
    }

    private void sample() {
        worker.removeCallbacks(sampleTask);
        if (listeners.getRegisteredCallbackCount() == 0) {
            stopReader();
            return;
        }
        try {
            update(findPen());
        } catch (RuntimeException error) {
            Log.w(TAG, "Pen state unavailable", error);
        }
        worker.postDelayed(sampleTask, SAMPLE_MS);
    }

    private void update(BluetoothDevice pen) {
        AccessoryState next = new AccessoryState();
        if (pen != null) {
            next.connected = pen.isConnected();
            next.name = pen.getName().substring("Xiaomi ".length());
            if (next.connected) {
                readInformation(pen);
                int level = pen.getBatteryLevel();
                next.batteryLevel = level >= 0 ? level : readLevel;
            } else stopReader();
            if (pen.getAddress().equals(readAddress)) next.firmwareVersion = firmware;
        }
        ChargeStatus charge = PenChargingState.read();
        if (charge.level >= 0 && (pen == null
                || charge.address.equals(ChargeStatus.address(pen.getAddress())))) {
            next.batteryLevel = charge.level;
            next.charging = charge.charging();
        }

        PenModel nextModel = pen == null ? model : model(pen);
        if (nextModel != model) {
            model = nextModel;
            notifyListeners(IAccessoryListener::onSettingsChanged);
        }
        if (next.equals(state)) return;
        state = next;
        notifyListeners(listener -> listener.onStateChanged(next));
    }

    /** One time for each connection while the page is visible. */
    private void readInformation(BluetoothDevice pen) {
        if (reader != null && pen.getAddress().equals(readAddress)) return;
        stopReader();
        if (!pen.getAddress().equals(readAddress)) {
            readAddress = pen.getAddress(); firmware = null;
            readLevel = AccessoryState.LEVEL_UNKNOWN;
        }
        reader = new PenInformationReader(worker, new PenInformationReader.Listener() {
            @Override public void onBattery(int level) { readLevel = level; }
            @Override public void onFirmware(String revision) { firmware = revision; }
        });
        reader.start(this, pen);
    }

    private void stopReader() {
        if (reader != null) reader.close();
        reader = null;
    }

    private interface ListenerCall { void run(IAccessoryListener listener) throws RemoteException; }

    /** Only the worker calls it: RemoteCallbackList does not permit two broadcasts at a time. */
    private void notifyListeners(ListenerCall call) {
        listeners.broadcast(listener -> {
            try {
                call.run(listener);
            } catch (RemoteException gone) {
                // RemoteCallbackList removes the listener.
            }
        });
    }
}
