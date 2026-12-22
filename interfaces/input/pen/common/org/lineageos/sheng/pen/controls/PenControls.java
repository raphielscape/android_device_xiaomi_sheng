// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.pen.controls;

/** Device-owned shortcut vocabulary that the service stores. */
public final class PenControls {
    private PenControls() {}
    public static final String PREFIX = "sheng_pen_";
    public static final String SENSITIVITY = PREFIX + "squeeze_sensitivity";
    public static final String VIBRATION = PREFIX + "gesture_vibration";
    /** The largest level of the accessory commands. */
    public static final int MAX_SENSITIVITY = 4, MAX_VIBRATION = 5;
    public static final String MENU = PREFIX + "menu_actions";
    public static final String APP_OVERRIDES = PREFIX + "app_overrides";

    public enum Action {
        NONE, MENU, BACK, HOME, RECENTS, MEDIA, SCREENSHOT, ASSISTANT, SETTINGS, UNDO, REDO,
        /** The mouse pointer. The name is in the stored settings. */
        LASER;
        public static Action read(String value, Action fallback) {
            if (value != null) for (Action action : values()) if (action.name().equals(value)) return action;
            return fallback;
        }
    }

    public enum Gesture {
        SQUEEZE(Action.MENU, 0),
        DOUBLE_TAP(Action.NONE, 3),
        SLIDE_UP(Action.NONE, 4),
        SLIDE_DOWN(Action.NONE, 4),
        PRIMARY(Action.MENU, 0),
        SECONDARY(Action.SCREENSHOT, 0);
        public final Action fallback;
        public final int haptic;
        Gesture(Action fallback, int haptic) { this.fallback = fallback; this.haptic = haptic; }
        public String key() { return PREFIX + "action_" + name().toLowerCase(java.util.Locale.ROOT); }
        public boolean longPress() { return this == PRIMARY || this == SECONDARY; }
    }

    public static final Action[] DEFAULT_MENU = {Action.BACK, Action.HOME, Action.RECENTS,
            Action.LASER, Action.SCREENSHOT, Action.SETTINGS};

    public static Action[] menu(String stored) {
        if (stored == null) return DEFAULT_MENU.clone();
        java.util.ArrayList<Action> result = new java.util.ArrayList<>();
        for (String token : stored.split(",")) {
            Action action = Action.read(token, Action.NONE);
            if (action != Action.NONE && action != Action.MENU && !result.contains(action)) result.add(action);
            if (result.size() == 6) break;
        }
        return result.isEmpty() ? DEFAULT_MENU.clone() : result.toArray(new Action[0]);
    }

    public static int level(String value, int fallback, int maximum) {
        try { int parsed = Integer.parseInt(value); return parsed >= 0 && parsed <= maximum ? parsed : fallback; }
        catch (RuntimeException invalid) { return fallback; }
    }
}
