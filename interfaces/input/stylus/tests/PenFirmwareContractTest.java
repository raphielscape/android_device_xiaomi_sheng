// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.stylus;

import java.util.ArrayList;
import java.util.List;

/**
 * Checks every frame the HAL builds against the P81C V0.0.33 MIPP dispatcher
 * (table at 0xa5804, dispatcher 0x412b4) and the handler facts recorded in the
 * firmware audits. It reads no firmware image; the facts below are the contract.
 */
public final class PenFirmwareContractTest {
    // Commands present in the P81C dispatch table that the HAL may send.
    // value = {minimum payload bytes the handler reads, reply payload length}
    private static int[] contract(int opcode) {
        switch (opcode) {
            case 0x30: return new int[] {30, 0};
            case 0x31: return new int[] {8, 0};
            case 0x32: return new int[] {3, 0};
            case 0x33: return new int[] {4, 0};
            case 0x50: return new int[] {1, 0};
            case 0x51: return new int[] {1, 0};
            case 0x5a: return new int[] {1, 1};
            case 0x5c: return new int[] {4, 1};
            case 0x5e: return new int[] {1, 0};
            case 0x5f: case 0x63: case 0x64: return new int[] {1, 1};
            case 0x61: return new int[] {1, 0};
            default: return null;
        }
    }
    private static int checks;
    private static void check(boolean ok, String what) {
        checks++;
        if (!ok) throw new AssertionError(what);
    }
    private static void frame(byte[] f, boolean hasReplyLength) {
        int op = f[0] & 255;
        int[] c = contract(op);
        check(c != null, "opcode 0x" + Integer.toHexString(op) + " is not a P81C command the HAL may send");
        // Dispatcher rule: msg[1] + 2 == received length, else the frame is dropped.
        check((f[1] & 255) + 2 == f.length, "length byte of 0x" + Integer.toHexString(op));
        check((f[1] & 255) >= c[0], "payload of 0x" + Integer.toHexString(op) + " is shorter than the handler reads");
        if (hasReplyLength) check(PenFeatureCommands.replyLength(f) == c[1], "reply length of 0x" + Integer.toHexString(op));
    }
    public static void main(String[] args) {
        byte[] address = {1, 2, 3, 4, 5, 6};
        // Frame shape is checked over the whole byte ID domain that checkId accepts; the firmware only allocates 0..3.
        for (int id = 0; id <= 255; id++) {
            frame(MippProfile.parameters(address, id, false), false);
            frame(MippProfile.parameters(address, id, true), false);
            frame(MippProfile.voltage(id), false);
            for (int index = 0; index <= 3; index++) frame(MippProfile.frequency(id, index), false);
        }
        frame(MippProfile.timestamp(0), false);
        frame(MippProfile.timestamp(0xffffffffL), false);
        for (int dock = -1; dock <= 2; dock++) frame(MippProfile.dockState(dock), false);
        frame(MippProfile.proScreenState(PenModel.PRO, true), false);
        frame(MippProfile.proScreenState(PenModel.PRO, false), false);
        for (int s = 0; s <= 4; s++) for (int v = 0; v <= 5; v++)
            for (byte[] f : PenFeatureCommands.configure(s, v)) frame(f, true);
        for (int kind = 3; kind <= 5; kind++) for (int s = 0; s <= 4; s++)
            frame(PenFeatureCommands.haptic(kind, s), true);
        // The 0x5c reply status is 1 only when the payload is exactly four bytes.
        for (byte[] f : PenFeatureCommands.configure(2, 3))
            if ((f[0] & 255) == 0x5c) check(f[1] == 4, "0x5c payload must be exactly 4 bytes");
        // The 0x30 handler reads payload[30..31]: the HAL frame must carry the stock tail.
        byte[] p = MippProfile.parameters(address, 0, false);
        check(p.length == 32 && (p[30] & 255) == 0xf4 && p[31] == 1, "0x30 tail bytes");
        // Frequency index 0 must send 40 and others 60 in the slot volume field the 0x32 handler also writes.
        check(MippProfile.frequency(0, 0)[8] == 40 && MippProfile.voltage(0)[3] == 40, "40/40 slot agreement");
        System.out.println("PenFirmwareContractTest passed " + checks + " checks");
    }
}
