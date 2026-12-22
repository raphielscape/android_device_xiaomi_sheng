// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.keyboard;

/** The state for the settings page. The keyboard worker writes it, each thread can read it. */
final class KeyboardStatus {
    /** The backlight counts as available until the keyboard reports a type without one. */
    record Snapshot(boolean connected, boolean backlight, String firmware) {}

    private static final Snapshot DISCONNECTED = new Snapshot(false, true, null);
    private volatile Snapshot current = DISCONNECTED;
    private volatile Runnable listener;

    Snapshot get() { return current; }

    /** Null stops the reports. The worker calls the listener. */
    void setListener(Runnable next) { listener = next; }

    /** Null means that the state cannot be read. This is not a disconnection. */
    void connection(Boolean connected) {
        if (connected == null || connected == current.connected) return;
        set(connected ? new Snapshot(true, true, null) : DISCONNECTED);
    }

    /** The keyboard sent its type and its firmware version. */
    void identified(boolean backlight, String firmware) {
        if (current.connected) set(new Snapshot(true, backlight, firmware));
    }

    private void set(Snapshot next) {
        if (next.equals(current)) return;
        current = next;
        Runnable target = listener;
        if (target != null) target.run();
    }
}
