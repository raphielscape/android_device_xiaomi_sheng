// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.stylus;

import java.nio.file.Files;
import java.nio.file.Path;

/** Run with app_process against a fresh, writable scratch directory. */
public final class PenInputCutoverTest {
    private static void check(boolean valid, String reason) {
        if (!valid) throw new AssertionError(reason);
    }

    public static void main(String[] args) throws Exception {
        Path journal = Path.of(args[0], "pro-input-lease.json");
        Path backup = journal.resolveSibling(journal.getFileName() + ".bak");
        Path staging = journal.resolveSibling(journal.getFileName() + ".new");
        check(!Files.exists(journal) && !Files.exists(backup) && !Files.exists(staging),
                "scratch directory must not contain a prior journal");
        try {
            check(PenInputCutover.ready(journal.toFile(), 8), "a fresh install does not need an extra reboot");
            String legacy = "{\"version\":2,\"boot\":8,\"entries\":[{\"ownedIds\":[23]}]}";
            Files.writeString(journal, legacy);
            check(!PenInputCutover.ready(journal.toFile(), 8), "same-boot legacy debt blocks the new lease");
            check(!PenInputCutover.ready(journal.toFile(), 7), "a future stamp cannot certify a reboot");
            check(!PenInputCutover.ready(journal.toFile(), -1), "unknown boot generation blocks the new lease");
            check(PenInputCutover.ready(journal.toFile(), 9), "a reboot invalidates old input debt");
            check(Files.readString(journal).equals(legacy), "the cutover never rewrites legacy authority");
            Files.writeString(journal, "{\"version\":2,\"boot\":8,\"entries\":[]}");
            check(PenInputCutover.ready(journal.toFile(), 8), "a current empty journal is not legacy debt");
            Files.writeString(backup, legacy);
            check(!PenInputCutover.ready(journal.toFile(), 8), "the legacy backup takes precedence");
            Files.delete(journal);
            check(!PenInputCutover.ready(journal.toFile(), 8), "an absent base does not hide a backup");
            check(PenInputCutover.ready(journal.toFile(), 9), "the older backup does not block after reboot");
            check(Files.readString(backup).equals(legacy), "cutover keeps the legacy backup in place");
            Files.delete(backup);
            Files.writeString(staging, legacy);
            check(!PenInputCutover.ready(journal.toFile(), 9), "an orphan staging file fails closed");
            Files.delete(staging);
            Files.writeString(journal, "{\"version\":2,\"boot\":8}");
            check(!PenInputCutover.ready(journal.toFile(), 9), "a boot stamp without the journal schema fails closed");
            Files.writeString(journal, "{broken");
            check(!PenInputCutover.ready(journal.toFile(), 9), "an unreadable legacy stamp fails closed");
            System.out.println("PASS pen input cutover");
        } finally {
            Files.deleteIfExists(backup);
            Files.deleteIfExists(staging);
            Files.deleteIfExists(journal);
        }
    }
}
