// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.stylus;

import com.helluva.accessory.PenAction;
import com.helluva.accessory.PenGesture;
import java.util.ArrayList;
import java.util.EnumSet;
import java.util.List;
import org.lineageos.sheng.pen.controls.PenControls.Action;
import org.lineageos.sheng.pen.controls.PenControls.Gesture;

/** What each pen model has, in the values of the Settings interface. */
public final class PenCapabilities {
    /** A gesture that Settings shows. The user can change it only if {@link #setting} is not null. */
    public static final class Item {
        /** A value of PenGesture. */
        public final int gesture;
        /** Where the service stores the action, or null if the action is fixed. */
        public final Gesture setting;
        /** The fixed action, a value of PenAction. */
        public final int fixedAction;

        private Item(int gesture, Gesture setting, int fixedAction) {
            this.gesture = gesture; this.setting = setting; this.fixedAction = fixedAction;
        }
    }

    // PenShortcutController scrolls for the swipes, and holds the mouse pointer for button 3.
    private static final List<Item> PRO = List.of(
            new Item(PenGesture.SQUEEZE, Gesture.SQUEEZE, PenAction.NONE),
            new Item(PenGesture.DOUBLE_TAP, Gesture.DOUBLE_TAP, PenAction.NONE),
            new Item(PenGesture.SWIPE_UP, null, PenAction.SCROLL_UP),
            new Item(PenGesture.SWIPE_DOWN, null, PenAction.SCROLL_DOWN));
    private static final List<Item> FOCUS = List.of(
            new Item(PenGesture.BUTTON_1, Gesture.SECONDARY, PenAction.NONE),
            new Item(PenGesture.BUTTON_2, Gesture.PRIMARY, PenAction.NONE),
            new Item(PenGesture.HOLD_BUTTON_3, null, PenAction.MOUSE_POINTER));

    private PenCapabilities() {}

    /** The gestures of the model in the order of the page. Null: no pen is known. */
    public static List<Item> gestures(PenModel model) {
        if (model == null) return List.of();
        return model == PenModel.PRO ? PRO : FOCUS;
    }

    /** Where to store the action of a gesture. */
    public static Gesture setting(PenModel model, int gesture) {
        for (Item item : gestures(model))
            if (item.gesture == gesture && item.setting != null) return item.setting;
        throw new IllegalArgumentException("The pen cannot change the gesture " + gesture);
    }

    /** PenGattSession sends the accessory commands only to this model. */
    public static boolean hasLevels(PenModel model) { return model == PenModel.PRO; }

    public static int[] gestureActions() { return values(EnumSet.allOf(Action.class)); }

    public static int[] menuActions() {
        return values(EnumSet.complementOf(EnumSet.of(Action.NONE, Action.MENU)));
    }

    private static int[] values(EnumSet<Action> actions) {
        List<Integer> result = new ArrayList<>();
        for (Action action : actions) result.add(value(action));
        return result.stream().mapToInt(Integer::intValue).toArray();
    }

    /** The value of PenAction for a stored action. */
    public static int value(Action action) {
        switch (action) {
            case NONE: return PenAction.NONE;
            case MENU: return PenAction.SHORTCUT_MENU;
            case BACK: return PenAction.BACK;
            case HOME: return PenAction.HOME;
            case RECENTS: return PenAction.RECENTS;
            case MEDIA: return PenAction.PLAY_PAUSE;
            case SCREENSHOT: return PenAction.SCREENSHOT;
            case ASSISTANT: return PenAction.ASSISTANT;
            case SETTINGS: return PenAction.PEN_SETTINGS;
            case UNDO: return PenAction.UNDO;
            case REDO: return PenAction.REDO;
            case LASER: return PenAction.MOUSE_POINTER;
            default: throw new IllegalArgumentException("No value for " + action);
        }
    }

    /** The action to store for a value of PenAction. */
    public static Action action(int value) {
        for (Action action : Action.values()) if (value(action) == value) return action;
        throw new IllegalArgumentException("The user cannot select the action " + value);
    }
}
