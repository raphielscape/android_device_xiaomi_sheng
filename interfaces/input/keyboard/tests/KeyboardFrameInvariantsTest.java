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
        // Bridge firmware rules (OS3.0.3.0 /odm/firmware/MCU_Upgrade.bin, "XM_N81A-125-1107"): the I2C
        // receive path accepts a frame only if its second byte is 0x32 and its route byte is 0x4e or
        // 0x4f. The link parser needs protocol 0x80 and a target of 0x38, 0x39 or 0x18. It copies 32
        // bytes of a route 0x4e frame but 64 bytes of a route 0x4f frame into a zeroed buffer, so the
        // checksum at 6+len must lie inside the copy: len <= 25 on route 0x4e, len <= 57 on 0x4f.
        int route = f[4] & 255, protocol = f[5] & 255, target = f[7] & 255;
        check(route == 0x4e || route == 0x4f, name + " route");
        check(protocol == 0x30 || protocol == 0x31, name + " protocol");
        check(target == 0x38 || target == 0x39 || target == 0x18, name + " target");
        check(6 + len < (route == 0x4e ? 32 : 64), name + " checksum inside the bridge copy");
        // Protocol 0x30 on target 0x38 dispatches buf[4] (our command byte) through an 18-entry jump table at
        // image offset 0xbcb0. Entries 2..11 hold ASCII string data, not code, so only 0, 1 and 12..17 may be sent.
        int command = f[8] & 255;
        if (protocol == 0x30) check(command <= 1 || (command >= 12 && command <= 17), name + " protocol 0x30 command has code behind it");
    }
    /**
     * Differential check against the stock transport. The OEM keyboard HAL strips AA 42 from the
     * 68-byte envelope and writes the remaining 66 bytes to /dev/nanodev0 (native/KeyboardLinkProbe.c,
     * send_command). Rebuild that probe frame independently and compare byte for byte.
     */
    private static void stockWire(byte[] frame, boolean wake, boolean power) {
        byte[] stock = new byte[66];
        byte[] head = power
                ? new byte[]{0x32, 0, 0x4e, 0x31, (byte) 0x80, 0x38, 0x25, 1, (byte) (wake ? 1 : 0)}
                : new byte[]{0x32, 0, 0x4e, 0x30, (byte) 0x80, 0x38, 0x01, 1, 0};
        System.arraycopy(head, 0, stock, 0, head.length);
        for (int i = 2; i < 9; ++i) stock[9] += stock[i];
        check(Arrays.equals(Arrays.copyOfRange(frame, 2, 68), stock), "matches stock 66-byte write");
    }

    /**
     * Real MCU-to-host frames from the tablet kernel log (nano_charge: recv data1), captured while the
     * keyboard was undocked: report 0x22 command 0xf0 (2-byte payload) and report 0x23 command 0xa2
     * (13-byte payload). Each must pass validReply, and no strict prefix may pass.
     */
    private static void capturedFrames() {
        String[] hex = {
            "22 31 38 80 f0 02 25 00 22",
            "23 31 38 80 a2 0d 01 00 ff 00 00 00 01 10 f9 ff 4f 50 00 63",
            "23 31 38 80 a2 0d 01 00 ff 00 00 00 01 10 f9 ff 4f 61 00 74",
            "23 31 38 80 a2 0d 01 00 ff 00 00 00 01 10 f9 ff 4f 70 00 83",
        };
        for (String line : hex) {
            String[] t = line.split(" ");
            byte[] f = new byte[t.length];
            for (int i = 0; i < f.length; i++) f[i] = (byte) Integer.parseInt(t[i], 16);
            check(KeyboardProtocol.validReply(f), "captured frame accepted: " + line);
            for (int n = 0; n < f.length; n++) check(!KeyboardProtocol.validReply(Arrays.copyOf(f, n)), "captured prefix rejected");
            for (int i = 0; i < f.length; i++) {
                byte[] g = f.clone(); g[i] ^= 0x01;
                check(!KeyboardProtocol.validReply(g) || i == 5, "captured frame bit flip at " + i);
            }
        }
    }

    /**
     * Cross-check against an independent public implementation of the same wire format (the
     * SharkyWoA/NanosicKeyboard Windows driver, Wn8030.c). Its 66-byte control frame is
     * {0x32, 0, route, protocol, 0x80, 0x38, command, length, payload..., sum8 of bytes 2..7+length}
     * with a payload limit of 57 bytes. The formula is restated here; no code is copied.
     */
    private static byte[] refFrame(int route, int protocol, int command, byte[] payload) {
        byte[] f = new byte[66];
        f[0] = 0x32; f[2] = (byte) route; f[3] = (byte) protocol; f[4] = (byte) 0x80; f[5] = 0x38;
        f[6] = (byte) command; f[7] = (byte) payload.length;
        System.arraycopy(payload, 0, f, 8, payload.length);
        int sum = 0; for (int i = 2; i < 8 + payload.length; i++) sum += f[i] & 255;
        f[8 + payload.length] = (byte) sum;
        return f;
    }

    private static void against(byte[] frame, byte[] ref, String name) {
        check(frame.length == 68 && (frame[0] & 255) == 0xaa && frame[1] == 0x42, name + " envelope");
        check(Arrays.equals(Arrays.copyOfRange(frame, 2, 68), ref), name + " matches independent framing");
    }

    private static void independentReference() {
        for (int on = 0; on < 2; on++) {
            against(KeyboardProtocol.feature(0x21, on == 1), refFrame(0x4e, 0x31, 0x21, new byte[]{(byte) on}), "touchpad");
            against(KeyboardProtocol.feature(0x25, on == 1), refFrame(0x4e, 0x31, 0x25, new byte[]{(byte) on}), "power");
        }
        for (int v = 0; v <= 100; v++)
            against(KeyboardProtocol.backlight(v), refFrame(0x4e, 0x31, 0x23, new byte[]{(byte) v}), "backlight " + v);
        against(KeyboardProtocol.authStart(), refFrame(0x4f, 0x31, 0x31, "MIAUTH".getBytes()), "auth init");
        byte[] meta = {1, 2, 3, 4}, chal = new byte[16], token = new byte[16];
        for (int i = 0; i < 16; i++) { chal[i] = (byte) (0x10 + i); token[i] = (byte) (0xa0 + i); }
        byte[] body = new byte[20];
        System.arraycopy(meta, 0, body, 0, 4); System.arraycopy(chal, 0, body, 4, 16);
        against(KeyboardProtocol.challenge(meta, chal), refFrame(0x4f, 0x31, 0x32, body), "auth challenge");
        against(KeyboardProtocol.token(token), refFrame(0x4f, 0x31, 0x33, token), "auth token");
        // Payload limit shared by both: 57 bytes, from 66 - 9.
        check(10 + 57 + 1 == 68, "57-byte payload fits the 68-byte envelope exactly");
    }

    public static void main(String[] args) {
        independentReference();
        capturedFrames();
        stockWire(KeyboardProtocol.version(0x38), false, false);
        stockWire(KeyboardProtocol.feature(0x25, true), true, true);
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
