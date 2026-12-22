// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.keyboard;

public final class KeyboardStatusTest {
    public static void main(String[] args) {
        var status = new KeyboardStatus();
        status.identified(false, "0141"); // A late reply of a keyboard that is gone.
        check(status, false, true, null);
        status.connection(true); // The keyboard works without a listener.
        int[] reports = {0};
        status.setListener(() -> ++reports[0]);
        status.connection(true);
        status.connection(null); // An unreadable state is not a disconnection.
        check(status, true, true, null);
        status.identified(false, "0141");
        status.identified(false, "0141");
        check(status, true, false, "0141");
        if (reports[0] != 1) throw new AssertionError("reports " + reports[0]);
        status.connection(false);
        check(status, false, true, null);
        if (reports[0] != 2) throw new AssertionError("reports " + reports[0]);
        status.setListener(null);
        status.connection(true);
        if (reports[0] != 2) throw new AssertionError("reports " + reports[0]);
        System.out.println("PASS keyboard status reports");
    }

    private static void check(KeyboardStatus status, boolean connected, boolean backlight,
            String firmware) {
        var expected = new KeyboardStatus.Snapshot(connected, backlight, firmware);
        if (!status.get().equals(expected)) throw new AssertionError(status.get() + " != " + expected);
    }
}
