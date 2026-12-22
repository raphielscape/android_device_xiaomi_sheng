// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.pen.controls;

import android.content.Context;
import android.provider.Settings;

/** Android stores these preferences separately for each tablet user. */
public final class PenControlsSettings {
    private PenControlsSettings() {}
    public static String read(Context context, String key, int user) {
        return Settings.Secure.getStringForUser(context.getContentResolver(), key, user);
    }
    public static PenControls.Action action(Context context, PenControls.Gesture gesture, int user) {
        return PenControls.Action.read(read(context, gesture.key(), user), gesture.fallback);
    }
    public static int sensitivity(Context context, int user) {
        // The default is the OEM P81C initialization.
        return PenControls.level(read(context, PenControls.SENSITIVITY, user), 2, PenControls.MAX_SENSITIVITY);
    }
    public static int vibration(Context context, int user) {
        return PenControls.level(read(context, PenControls.VIBRATION, user), 3, PenControls.MAX_VIBRATION);
    }
    public static boolean write(Context context, String key, String value, int user) {
        boolean allowed = key.equals(PenControls.MENU) || key.equals(PenControls.APP_OVERRIDES)
                || key.equals(PenControls.SENSITIVITY) || key.equals(PenControls.VIBRATION);
        for (PenControls.Gesture gesture : PenControls.Gesture.values()) allowed |= key.equals(gesture.key());
        if (!allowed) throw new IllegalArgumentException("Unknown pen preference");
        return Settings.Secure.putStringForUser(context.getContentResolver(), key, value, user);
    }
}
