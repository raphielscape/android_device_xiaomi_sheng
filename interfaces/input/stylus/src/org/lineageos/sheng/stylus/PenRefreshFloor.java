// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.stylus;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.channels.FileChannel;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.nio.file.StandardOpenOption;

/**
 * Raises the user's peak refresh-rate setting to a floor while the pen needs it, and puts the
 * user's value back afterwards. A journal on disk makes the change undoable after a crash.
 *
 * <p>The journal is written before the setting changes. {@link #restore()} puts the original value
 * back only if the setting still holds the value this class wrote, so a change that the user made
 * in the meantime is kept. A user who picks exactly the floor value during a session cannot be told
 * apart from this class and gets the original value back.
 */
public final class PenRefreshFloor {
    /** The user's peak refresh-rate setting. */
    public interface Setting {
        /** The stored value in Hz, or null if the user never set one. */
        Float get() throws IOException;
        void set(float hz) throws IOException;
    }

    /** One durable record. A write must be complete or absent after a crash. */
    public interface Journal {
        /** The record, or null if none exists. */
        String read() throws IOException;
        void write(String record) throws IOException;
        void delete() throws IOException;
    }

    public enum Outcome { NONE, RESTORED, USER_CHANGED, DISCARDED }

    private static final String VERSION = "v1";
    private final Setting setting;
    private final Journal journal;

    public PenRefreshFloor(Setting setting, Journal journal) {
        this.setting = setting;
        this.journal = journal;
    }

    /**
     * Raises the setting to {@code floorHz} if it is lower. Returns true if the setting changed.
     * A record left by an earlier session is applied first. If this throws, the setting is unchanged
     * or the journal still describes the change, so {@link #restore()} stays correct.
     */
    public synchronized boolean raise(float floorHz) throws IOException {
        if (!(floorHz > 0f) || Float.isInfinite(floorHz)) {
            throw new IllegalArgumentException("Invalid refresh-rate floor");
        }
        restore();
        Float current = setting.get();
        if (current == null || current >= floorHz) return false;
        journal.write(VERSION + " " + current + " " + floorHz);
        try {
            setting.set(floorHz);
        } catch (IOException | RuntimeException error) {
            try { journal.delete(); } catch (IOException suppressed) { error.addSuppressed(suppressed); }
            throw error;
        }
        return true;
    }

    /**
     * Applies and removes the journal. If this throws, the journal is kept so that a later call
     * can finish the work.
     */
    public synchronized Outcome restore() throws IOException {
        String record = journal.read();
        if (record == null) return Outcome.NONE;
        float[] values = parse(record);
        if (values == null) {
            journal.delete();
            return Outcome.DISCARDED;
        }
        Float current = setting.get();
        Outcome outcome = Outcome.USER_CHANGED;
        if (current != null && current == values[1]) {
            setting.set(values[0]);
            outcome = Outcome.RESTORED;
        }
        journal.delete();
        return outcome;
    }

    /** Returns {original, written}, or null if the record is not one this class could have written. */
    private static float[] parse(String record) {
        String[] parts = record.trim().split(" ");
        if (parts.length != 3 || !VERSION.equals(parts[0])) return null;
        try {
            float original = Float.parseFloat(parts[1]), written = Float.parseFloat(parts[2]);
            if (!(original > 0f) || !(written > original) || Float.isInfinite(written)) return null;
            return new float[] {original, written};
        } catch (NumberFormatException invalid) {
            return null;
        }
    }

    /** A journal in one file. The record replaces the old one by an atomic rename. */
    public static final class FileJournal implements Journal {
        private final File file, temporary;

        public FileJournal(File file) {
            this.file = file;
            this.temporary = new File(file.getPath() + ".tmp");
        }

        @Override public String read() throws IOException {
            if (!file.exists()) return null;
            return new String(Files.readAllBytes(file.toPath()), StandardCharsets.UTF_8);
        }

        @Override public void write(String record) throws IOException {
            try (FileOutputStream out = new FileOutputStream(temporary)) {
                out.write(record.getBytes(StandardCharsets.UTF_8));
                out.getFD().sync();
            }
            Files.move(temporary.toPath(), file.toPath(), StandardCopyOption.ATOMIC_MOVE);
            File directory = file.getAbsoluteFile().getParentFile();
            // Best effort: some file systems refuse to open a directory. The record is already
            // complete; this only makes the rename itself survive a power loss.
            try (FileChannel channel = FileChannel.open(directory.toPath(), StandardOpenOption.READ)) {
                channel.force(true);
            } catch (IOException unsupported) {
                // Intentionally ignored.
            }
        }

        @Override public void delete() throws IOException {
            Files.deleteIfExists(file.toPath());
            Files.deleteIfExists(temporary.toPath());
        }
    }
}
