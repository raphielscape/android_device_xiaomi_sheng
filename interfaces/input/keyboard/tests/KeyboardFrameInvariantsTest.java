// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.keyboard;

import java.util.Arrays;

/** Exhaustive frame-shape invariants of KeyboardProtocol. Synthetic frames only; no hardware. */
public final class KeyboardFrameInvariantsTest {
    private static int checks, lengthFlips, lengthFlipsAccepted;
    private static void check(boolean ok, String what) { checks++; if (!ok) throw new AssertionError(what); }

    /** Request frames: fixed header, length byte, checksum over bytes 4..9+len placed at 10+len, zero padding. */
    private static void requestFrame(byte[] f, String name) {
        check(f.length == 68, name + " length");
        check((f[0] & 255) == 0xaa && f[1] == 0x42 && f[2] == 0x32 && f[3] == 0, name + " header");
        check((f[6] & 255) == 0x80, name + " direction");
        int len = f[9] & 255;
        check(len + 11 <= f.length, name + " payload fits");
        int sum = 0; for (int i = 4; i < 10 + len; i++) sum += f[i] & 255;
        check(f[10 + len] == (byte) sum, name + " checksum position and range");
        for (int i = 11 + len; i < f.length; i++) check(f[i] == 0, name + " padding");
    }
    public static void main(String[] args) {
        requestFrame(KeyboardProtocol.version(0x38), "version kb");
        requestFrame(KeyboardProtocol.version(0x18), "version mcu");
        requestFrame(KeyboardProtocol.authStart(), "auth start");
        for (int on = 0; on < 2; on++) {
            requestFrame(KeyboardProtocol.feature(0x21, on == 1), "touchpad");
            requestFrame(KeyboardProtocol.feature(0x25, on == 1), "power");
        }
        for (int v = 0; v <= 100; v++) requestFrame(KeyboardProtocol.backlight(v), "backlight " + v);
        byte[] meta = new byte[4], chal = new byte[16];
        for (int a = 0; a < 256; a++) {
            Arrays.fill(meta, (byte) a); Arrays.fill(chal, (byte) (255 - a));
            requestFrame(KeyboardProtocol.challenge(meta, chal), "challenge");
            requestFrame(KeyboardProtocol.token(chal), "token");
        }
        // Replies: checksum covers bytes 0..5+payload. Every single-byte change of a valid reply is rejected
        // (an 8-bit sum changes by a nonzero delta), and every truncation is rejected.
        int[] reports = {0x22, 0x23, 0x24, 0x26}, protocols = {0x30, 0x31}, sources = {0x38, 0x18};
        for (int report : reports) for (int protocol : protocols) for (int source : sources)
            for (int payload = 0; payload <= 40; payload++) {
                byte[] r = new byte[payload + 7 + 3];
                r[0] = (byte) report; r[1] = (byte) protocol; r[2] = (byte) source; r[3] = (byte) 0x80;
                r[4] = 1; r[5] = (byte) payload;
                for (int i = 0; i < payload; i++) r[6 + i] = (byte) (i * 7 + payload);
                r[6 + payload] = KeyboardProtocol.sum(r, 0, 6 + payload);
                check(KeyboardProtocol.validReply(r), "valid reply accepted");
                for (int n = 0; n < payload + 7; n++) check(!KeyboardProtocol.validReply(Arrays.copyOf(r, n)), "truncation rejected");
                for (int i = 0; i < payload + 7; i++) for (int bit = 0; bit < 8; bit++) {
                    byte[] c = r.clone(); c[i] ^= 1 << bit;
                    boolean accepted = KeyboardProtocol.validReply(c);
                    if (i == 5) { lengthFlips++; if (accepted) lengthFlipsAccepted++; }
                    else check(!accepted, "single-bit corruption at " + i);
                }
            }
        // Counterexample, not an invariant: a flipped length bit moves the expected checksum position, and an
        // 8-bit additive sum accepts a few of those frames (7 of 5248 for these fixtures, e.g. report 0x22,
        // protocol 0x30, source 0x18, payload 13 -> 12). The wire format is the MCU's. Guard the rate so a
        // weaker validReply shows up here.
        check(lengthFlipsAccepted > 0 && lengthFlipsAccepted * 100 < lengthFlips, "length-flip acceptance below 1%");
        System.out.println("KeyboardFrameInvariantsTest passed " + checks + " checks; length-bit flips accepted "
                + lengthFlipsAccepted + "/" + lengthFlips);
    }
}
