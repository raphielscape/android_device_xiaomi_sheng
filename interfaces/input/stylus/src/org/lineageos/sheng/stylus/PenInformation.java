// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.stylus;

import java.nio.charset.StandardCharsets;

/** Parsers for the Bluetooth Device Information and Battery services. */
public final class PenInformation {
    private PenInformation() {}

    /** From 0 to 100, or -1. */
    public static int battery(byte[] value) {
        if (value == null || value.length != 1 || (value[0] & 255) > 100) return -1;
        return value[0] & 255;
    }

    /** A printable revision, or null. */
    public static String revision(byte[] value) {
        if (value == null || value.length == 0 || value.length > 64) return null;
        String revision = new String(value, StandardCharsets.UTF_8).trim();
        return revision.matches("[A-Za-z0-9][A-Za-z0-9._+ -]{0,63}") ? revision : null;
    }
}
