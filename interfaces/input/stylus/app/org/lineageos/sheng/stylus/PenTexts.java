// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.stylus;

import android.content.Context;
import android.content.pm.LauncherActivityInfo;
import org.lineageos.sheng.pen.controls.PenControls.Action;
import org.lineageos.sheng.pen.controls.PenMenuApps;
import org.lineageos.sheng.pen.controls.PenMenuEntry;

/** The texts for the items of the shortcut menu. */
final class PenTexts {
    private PenTexts() {}

    static String title(Context context, PenMenuEntry entry, int user) {
        if (entry.action != null) return context.getString(label(entry.action));
        LauncherActivityInfo app = PenMenuApps.resolve(context, entry, user);
        return app == null ? context.getString(R.string.menu_app_unavailable)
                : app.getLabel().toString();
    }

    /** The platform has a translation of the system actions. */
    private static int label(Action action) {
        switch (action) {
            case BACK: return com.android.internal.R.string.accessibility_system_action_back_label;
            case HOME: return com.android.internal.R.string.accessibility_system_action_home_label;
            case RECENTS:
                return com.android.internal.R.string.accessibility_system_action_recents_label;
            case SCREENSHOT:
                return com.android.internal.R.string.accessibility_system_action_screenshot_label;
            case UNDO: return com.android.internal.R.string.undo;
            case REDO: return com.android.internal.R.string.redo;
            case MEDIA: return R.string.action_play_pause;
            case ASSISTANT: return R.string.action_assistant;
            case SETTINGS: return R.string.action_settings;
            case LASER: return R.string.action_mouse_pointer;
            default: throw new IllegalArgumentException("Not a menu item: " + action);
        }
    }
}
