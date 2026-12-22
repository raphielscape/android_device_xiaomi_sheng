// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.keyboard;

import java.util.function.IntPredicate;

/** Tracks submissions, not hardware acknowledgements, on the keyboard link worker. */
final class KeyboardBacklight {
    static final String SETTING = "sheng_keyboard_backlight_percent";
    private int target = -1;
    private int submitted = -1;

    // Use the same hinge decision as pogo input while preserving unknown hall state.
    static int foldMode(int tabletMode, boolean angleBlocked) {
        return tabletMode == 0 && angleBlocked ? 1 : tabletMode;
    }

    /** The level for the settings page, or -1. The effective level is old after a disconnection. */
    static int reportedLevel(boolean automatic, boolean connected, int manual, int effective) {
        int level = !automatic ? manual : connected ? effective : -1;
        return level < 0 || level > 100 ? -1 : level;
    }

    void update(Boolean connected, int percent, int tabletMode) {
        target = !Boolean.TRUE.equals(connected) || percent < 0 || percent > 100
                || (tabletMode != 0 && tabletMode != 1) ? -1 : tabletMode == 1 ? 0 : percent;
    }

    void invalidate() { submitted = -1; }

    void apply(boolean usable, IntPredicate submit) {
        if (usable) submitLevel(target, submit);
    }

    // Darkness is temporary. Preserve the target for the next interactive session.
    void screenOff(IntPredicate submit) {
        submitLevel(0, submit);
    }

    private void submitLevel(int level, IntPredicate submit) {
        if (level >= 0 && level != submitted && submit.test(level)) submitted = level;
    }
}
