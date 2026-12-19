// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.stylus;

import android.content.ContentResolver;
import android.content.Context;
import android.hardware.display.DisplayManager;
import android.hardware.display.IDisplayManager;
import android.os.Binder;
import android.os.IBinder;
import android.os.RemoteException;
import android.os.ServiceManager;
import android.provider.Settings;
import android.util.Log;
import android.view.Display;
import java.io.File;
import java.io.IOException;

/**
 * A removable display-mode request. The pen loses contact within about 75 ms when the user's peak
 * refresh rate is below the requested rate, because that setting outranks a maximum-rate request.
 * So the lease also raises the peak setting to the requested rate and journals the user's value.
 * {@link #close()} and {@link #recover(Context)} put it back.
 */
public final class DisplayRateLease implements AutoCloseable {
    private static final String TAG = "ShengStylus";
    // A platform setting name; the constant is hidden from the public SDK.
    private static final String PEAK = "peak_refresh_rate";
    private static final String JOURNAL = "pen-refresh-floor.journal";

    private final DisplayManager displays;
    private final IDisplayManager service;
    private final PenRefreshFloor floor;
    private final IBinder token = new Binder();
    private boolean held;

    public DisplayRateLease(Context context) {
        displays = context.getSystemService(DisplayManager.class);
        service = IDisplayManager.Stub.asInterface(ServiceManager.getService("display"));
        if (displays == null || service == null) {
            throw new IllegalStateException("Display service unavailable");
        }
        floor = floorFor(context);
    }

    /** Applies a journal left by a process that died while it held the floor. */
    public static void recover(Context context) {
        try {
            PenRefreshFloor.Outcome outcome = floorFor(context).restore();
            if (outcome != PenRefreshFloor.Outcome.NONE) Log.i(TAG, "Refresh floor recovery: " + outcome);
        } catch (IOException | RuntimeException error) {
            Log.w(TAG, "Refresh floor recovery deferred", error);
        }
    }

    private static PenRefreshFloor floorFor(Context context) {
        ContentResolver resolver = context.getContentResolver();
        File journal = new File(context.createDeviceProtectedStorageContext().getFilesDir(), JOURNAL);
        return new PenRefreshFloor(new PenRefreshFloor.Setting() {
            @Override public Float get() throws IOException {
                String stored = Settings.System.getString(resolver, PEAK);
                if (stored == null) return null;
                try {
                    return Float.valueOf(stored);
                } catch (NumberFormatException invalid) {
                    throw new IOException("Unreadable " + PEAK, invalid);
                }
            }
            @Override public void set(float hz) throws IOException {
                if (!Settings.System.putFloat(resolver, PEAK, hz)) throw new IOException("Write failed: " + PEAK);
            }
        }, new PenRefreshFloor.FileJournal(journal));
    }

    public synchronized void acquire(float supportedRate) throws RemoteException {
        if (held) return;
        if (!Float.isFinite(supportedRate) || supportedRate <= 0) {
            throw new IllegalArgumentException("Invalid pen display rate");
        }
        Display display = displays.getDisplay(Display.DEFAULT_DISPLAY);
        if (display == null) throw new IllegalStateException("Built-in display unavailable");
        Display.Mode current = display.getMode();
        int selected = 0;
        for (Display.Mode mode : display.getSupportedModes()) {
            if (mode.getPhysicalWidth() == current.getPhysicalWidth()
                    && mode.getPhysicalHeight() == current.getPhysicalHeight()
                    && Math.abs(mode.getRefreshRate() - supportedRate) < 0.1f) {
                selected = mode.getModeId();
                break;
            }
        }
        if (selected == 0) throw new IllegalStateException("Supported pen display mode unavailable");
        // A maximum-rate request cannot lift a lower user peak, so raise that setting first. If this
        // fails the pen still works with the cap alone; the journal keeps any partial change undoable.
        try {
            if (floor.raise(supportedRate)) {
                Log.i(TAG, "Raised peak refresh rate to " + supportedRate + " Hz for the pen");
            }
        } catch (IOException | RuntimeException error) {
            Log.w(TAG, "Peak refresh rate not raised", error);
        }
        // This higher-priority system vote is removed by DisplayManager when this token's
        // process dies. Non-VRR panels also accept this cap; requestDisplayModes is ignored for such panels.
        held = true;
        service.requestMaxRefreshRate(token, Display.DEFAULT_DISPLAY, supportedRate);
    }

    /**
     * Removes the vote and restores the user's setting. If either step fails this throws and the
     * lease stays held, so that the caller can try again.
     */
    @Override public synchronized void close() throws RemoteException, IOException {
        if (!held) return;
        RemoteException voteFailure = null;
        try {
            service.requestMaxRefreshRate(token, Display.DEFAULT_DISPLAY, 0);
        } catch (RemoteException error) {
            voteFailure = error;
        }
        try {
            PenRefreshFloor.Outcome outcome = floor.restore();
            if (outcome != PenRefreshFloor.Outcome.NONE) Log.i(TAG, "Peak refresh rate: " + outcome);
        } catch (IOException | RuntimeException error) {
            if (voteFailure != null) error.addSuppressed(voteFailure);
            throw error;
        }
        if (voteFailure != null) throw voteFailure;
        held = false;
    }
}
