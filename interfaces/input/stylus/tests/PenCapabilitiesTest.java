// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.stylus;

import com.helluva.accessory.PenAction;
import com.helluva.accessory.PenGesture;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import org.lineageos.sheng.pen.controls.PenAppOverrides;
import org.lineageos.sheng.pen.controls.PenControls;
import org.lineageos.sheng.pen.controls.PenControls.Action;
import org.lineageos.sheng.pen.controls.PenControls.Gesture;

/** The values that the service gives to Settings, and the values that it accepts. */
public final class PenCapabilitiesTest {
    private static int checks;

    private static void check(boolean value, String reason) {
        checks++;
        if (!value) throw new AssertionError(reason);
    }

    private static void refused(Runnable call, String reason) {
        try { call.run(); } catch (IllegalArgumentException expected) { checks++; return; }
        throw new AssertionError(reason);
    }

    public static void main(String[] arguments) {
        Set<Integer> values = new HashSet<>();
        for (Action action : Action.values()) {
            check(values.add(PenCapabilities.value(action)), "one value for each action");
            check(PenCapabilities.action(PenCapabilities.value(action)) == action, "round trip");
        }
        for (int value : new int[] {PenAction.SCROLL_UP, PenAction.SCROLL_DOWN, -1, 99})
            refused(() -> PenCapabilities.action(value), "an action that the user cannot select");

        check(PenCapabilities.gestures(null).isEmpty(), "no pen, no gestures");
        // The service does not read an action for these gestures, so a setting has no effect.
        for (int gesture : new int[] {PenGesture.SWIPE_UP, PenGesture.SWIPE_DOWN, PenGesture.BUTTON_1})
            refused(() -> PenCapabilities.setting(PenModel.PRO, gesture), "Pro: fixed or missing");
        for (int gesture : new int[] {PenGesture.HOLD_BUTTON_3, PenGesture.SQUEEZE})
            refused(() -> PenCapabilities.setting(PenModel.FOCUS, gesture), "Focus: fixed or missing");
        refused(() -> PenCapabilities.setting(null, PenGesture.SQUEEZE), "no pen");
        check(PenCapabilities.setting(PenModel.PRO, PenGesture.SQUEEZE) == Gesture.SQUEEZE, "squeeze");
        // PEN_CONTROLS.md: button 1 takes a screenshot, button 2 opens the menu.
        check(PenCapabilities.setting(PenModel.FOCUS, PenGesture.BUTTON_1).fallback
                == Action.SCREENSHOT, "button 1");
        check(PenCapabilities.setting(PenModel.FOCUS, PenGesture.BUTTON_2).fallback
                == Action.MENU, "button 2");
        check(PenCapabilities.hasLevels(PenModel.PRO) && !PenCapabilities.hasLevels(PenModel.FOCUS)
                && !PenCapabilities.hasLevels(null), "only the Pro has levels");

        List<Integer> menu = Arrays.stream(PenCapabilities.menuActions()).boxed().toList();
        check(!menu.contains(PenAction.NONE) && !menu.contains(PenAction.SHORTCUT_MENU)
                && menu.size() == Action.values().length - 2, "actions of the menu");

        // A missing or a wrong stored value keeps the behavior of the pen without Settings.
        check(PenControls.level(null, 2, PenControls.MAX_SENSITIVITY) == 2
                && PenControls.level("5", 2, PenControls.MAX_SENSITIVITY) == 2
                && PenControls.level("0", 3, PenControls.MAX_VIBRATION) == 0, "stored levels");
        for (int sensitivity = 0; sensitivity <= PenControls.MAX_SENSITIVITY; sensitivity++)
            for (int vibration = 0; vibration <= PenControls.MAX_VIBRATION; vibration++)
                check(PenFeatureCommands.configure(sensitivity, vibration).length == 5,
                        "the pen commands accept each level");

        check(!PenAppOverrides.read(PenAppOverrides.write(List.of("a.b", "a.b,c.d")))
                .equals(new HashSet<>(List.of("a.b", "a.b,c.d"))), "a separator is not a name");

        check(PenInformation.battery(new byte[] {100}) == 100
                && PenInformation.battery(new byte[] {101}) == -1
                && PenInformation.battery(new byte[] {1, 2}) == -1
                && PenInformation.battery(null) == -1, "battery");
        check("1.2.3".equals(PenInformation.revision("1.2.3\0".getBytes(StandardCharsets.UTF_8)))
                && PenInformation.revision(new byte[0]) == null
                && PenInformation.revision("a\nb".getBytes(StandardCharsets.UTF_8)) == null, "revision");
        System.out.println("pen_settings_checks=" + checks);
    }
}
