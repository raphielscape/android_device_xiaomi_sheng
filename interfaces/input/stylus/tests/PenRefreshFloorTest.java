// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.stylus;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/**
 * Host check of the refresh-rate floor and its journal. It crashes the process before every
 * state-changing step and checks that the user's value is never lost or left raised.
 */
public final class PenRefreshFloorTest {
    private static final float FLOOR = 120f;
    private static int checks;

    private static void check(boolean valid, String what) {
        if (!valid) throw new AssertionError(what);
        checks++;
    }

    /** Thrown by a fake to model the process dying before a state-changing step. */
    private static final class Crash extends Error {
        private static final long serialVersionUID = 1L;
    }

    /** State that survives a crash: the setting and the journal. */
    private static final class World {
        Float peak;
        String record;
        int ops, crashAt = -1, failAt = -1;

        void step() throws IOException {
            if (ops == crashAt) throw new Crash();
            if (ops++ == failAt) { failAt = -1; throw new IOException("transient"); }
        }

        final PenRefreshFloor.Setting setting = new PenRefreshFloor.Setting() {
            @Override public Float get() { return peak; }
            @Override public void set(float hz) throws IOException { step(); peak = hz; }
        };
        final PenRefreshFloor.Journal journal = new PenRefreshFloor.Journal() {
            @Override public String read() { return record; }
            @Override public void write(String text) throws IOException { step(); record = text; }
            @Override public void delete() throws IOException { step(); record = null; }
        };
        PenRefreshFloor floor() { return new PenRefreshFloor(setting, journal); }
    }

    private static boolean same(Float a, Float b) { return a == null ? b == null : a.equals(b); }

    /**
     * One session: raise, a user action, restore. A crash makes a new instance recover from the
     * persisted state. userAction: 0 none, 1 user picks 60, 2 user picks 144, 3 user picks the floor.
     */
    private static void session(Float initial, int userAction, int crashAt, int failAt) {
        World world = new World();
        world.peak = initial;
        world.crashAt = crashAt;
        world.failAt = failAt;
        PenRefreshFloor floor = world.floor();
        boolean crashed = false, userActed = false;
        Float userValue = userAction == 1 ? Float.valueOf(60f) : userAction == 2 ? Float.valueOf(144f)
                : userAction == 3 ? Float.valueOf(FLOOR) : null;
        boolean raised = false;
        try {
            raised = floor.raise(FLOOR);
        } catch (Crash crash) {
            crashed = true;
        } catch (IOException transientFailure) {
            // A failed raise must leave the setting as the user had it and no journal behind.
            check(same(world.peak, initial) && world.record == null, "failed raise left state " + describe(world));
        }
        if (userValue != null) { world.peak = userValue; userActed = true; }
        if (!crashed) {
            try {
                floor.restore();
            } catch (Crash crash) {
                crashed = true;
            } catch (IOException transientFailure) {
                try { floor.restore(); } catch (IOException | Crash second) { throw new AssertionError("retry failed"); }
            }
        }
        world.crashAt = -1;
        world.failAt = -1;
        if (crashed) {
            try { world.floor().restore(); } catch (IOException none) { throw new AssertionError("recovery failed"); }
        }
        String label = "initial=" + initial + " user=" + userAction + " crashAt=" + crashAt
                + " failAt=" + failAt + " raised=" + raised + " -> " + describe(world);
        check(world.record == null, "journal left behind: " + label);
        if (!userActed) {
            check(same(world.peak, initial), "user's value not restored: " + label);
        } else if (userAction != 3) {
            check(same(world.peak, userValue), "user's change lost: " + label);
        } else {
            // Picking the floor value itself is the one case this design cannot tell from its own write.
            check(same(world.peak, initial) || same(world.peak, userValue), "unexpected value: " + label);
        }
    }

    private static String describe(World world) { return "peak=" + world.peak + " record=" + world.record; }

    private static void enumerate() {
        Float[] initials = {null, 30f, 60f, 90f, 119.9f, 120f, 144f};
        for (Float initial : initials) {
            for (int user = 0; user <= 3; user++) {
                for (int point = -1; point <= 6; point++) {
                    session(initial, user, point, -1);   // process death before step `point`
                    session(initial, user, -1, point);   // one failing step, then retry
                }
            }
        }
    }

    private static void basics() throws IOException {
        World world = new World();
        world.peak = 60f;
        PenRefreshFloor floor = world.floor();
        check(floor.raise(FLOOR), "60 Hz is raised");
        check(world.peak == 120f && "v1 60.0 120.0".equals(world.record), "raise value and journal " + describe(world));
        check(floor.restore() == PenRefreshFloor.Outcome.RESTORED && world.peak == 60f && world.record == null,
                "restore puts 60 back");
        check(floor.restore() == PenRefreshFloor.Outcome.NONE, "second restore does nothing");

        for (Float high : new Float[] {120f, 144f, 240f, null}) {
            World quiet = new World();
            quiet.peak = high;
            check(!quiet.floor().raise(FLOOR) && same(quiet.peak, high) && quiet.record == null,
                    "no change at " + high);
        }

        // A second raise without a restore (stale journal) first undoes the old change.
        World again = new World();
        again.peak = 90f;
        PenRefreshFloor twice = again.floor();
        check(twice.raise(FLOOR) && twice.raise(FLOOR) && again.peak == 120f, "raise twice stays raised");
        twice.restore();
        check(again.peak == 90f && again.record == null, "raise twice restores the first original");

        // The user lowers the setting during the session: that value wins.
        World user = new World();
        user.peak = 90f;
        user.floor().raise(FLOOR);
        user.peak = 60f;
        check(user.floor().restore() == PenRefreshFloor.Outcome.USER_CHANGED && user.peak == 60f
                && user.record == null, "user's lower value is kept");

        for (String bad : new String[] {"", "garbage", "v1 abc 120", "v1 120 60", "v1 60 60", "v2 60 120",
                "v1 -1 120", "v1 0 120", "v1 60 Infinity", "v1 60 NaN", "v1 60 120 extra", "v1 60"}) {
            World damaged = new World();
            damaged.peak = 120f;
            damaged.record = bad;
            check(damaged.floor().restore() == PenRefreshFloor.Outcome.DISCARDED && damaged.peak == 120f
                    && damaged.record == null, "damaged record '" + bad + "' is discarded untouched");
        }

        for (float invalid : new float[] {Float.NaN, 0f, -1f, Float.POSITIVE_INFINITY}) {
            try {
                new World().floor().raise(invalid);
                throw new AssertionError("invalid floor accepted: " + invalid);
            } catch (IllegalArgumentException expected) {
                checks++;
            }
        }

        // A setting that cannot be read must not be changed.
        World unreadable = new World();
        PenRefreshFloor blind = new PenRefreshFloor(new PenRefreshFloor.Setting() {
            @Override public Float get() throws IOException { throw new IOException("unreadable"); }
            @Override public void set(float hz) { throw new AssertionError("wrote an unreadable setting"); }
        }, unreadable.journal);
        try {
            blind.raise(FLOOR);
            throw new AssertionError("unreadable setting accepted");
        } catch (IOException expected) {
            check(unreadable.record == null, "no journal for an unreadable setting");
        }
    }

    private static void files() throws IOException {
        File directory = Files.createTempDirectory("pen-refresh-floor-").toFile();
        try {
            File file = new File(directory, "journal");
            PenRefreshFloor.FileJournal journal = new PenRefreshFloor.FileJournal(file);
            check(journal.read() == null, "no file, no record");
            journal.delete();
            journal.write("v1 90.0 120.0");
            check("v1 90.0 120.0".equals(journal.read()) && !new File(file.getPath() + ".tmp").exists(),
                    "record round trip leaves no temporary file");
            journal.write("v1 60.0 120.0");
            check("v1 60.0 120.0".equals(journal.read()), "a new record replaces the old one");
            // A crash after the temporary file and before the rename leaves the old record readable.
            Files.write(new File(file.getPath() + ".tmp").toPath(), "v1 1.0 2.0".getBytes(StandardCharsets.UTF_8));
            check("v1 60.0 120.0".equals(journal.read()), "a leftover temporary file is ignored");
            journal.write("v1 45.0 120.0");
            check("v1 45.0 120.0".equals(journal.read()), "write over a leftover temporary file");
            journal.delete();
            check(journal.read() == null && !new File(file.getPath() + ".tmp").exists(), "delete removes the record");
            try {
                new PenRefreshFloor.FileJournal(new File(directory, "missing/journal")).write("v1 60.0 120.0");
                throw new AssertionError("write into a missing directory succeeded");
            } catch (IOException expected) {
                checks++;
            }

            // End to end with the real file: the process dies after the raise, a new one recovers.
            World world = new World();
            world.peak = 90f;
            new PenRefreshFloor(world.setting, journal).raise(FLOOR);
            check(world.peak == 120f && new File(directory, "journal").exists(), "file journal written before use");
            PenRefreshFloor.Outcome outcome = new PenRefreshFloor(world.setting,
                    new PenRefreshFloor.FileJournal(file)).restore();
            check(outcome == PenRefreshFloor.Outcome.RESTORED && world.peak == 90f && !file.exists(),
                    "a new instance restores from the file");
        } finally {
            File[] left = directory.listFiles();
            if (left != null) for (File each : left) each.delete();
            directory.delete();
        }
    }

    public static void main(String[] args) throws Exception {
        basics();
        enumerate();
        files();
        System.out.println("pen_refresh_floor_checks=" + checks);
    }
}
