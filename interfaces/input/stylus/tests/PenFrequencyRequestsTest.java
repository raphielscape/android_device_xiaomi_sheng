// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.stylus;

/** Exhaustive host check of the panel frequency request queue; no hardware. */
public final class PenFrequencyRequestsTest {
    private static int checks;
    private static void check(boolean valid) {
        checks++;
        if (!valid) throw new AssertionError("Frequency queue check " + checks);
    }

    // Reference model: applying every request in order leaves, per pen id, the last requested index.
    private static void run(int[] ids, int[] indexes, int length, int first, int second) {
        PenFrequencyRequests queue = new PenFrequencyRequests();
        int[] expected = new int[256];
        java.util.Arrays.fill(expected, -1);
        for (int i = 0; i < length; i++) {
            queue.put(ids[i], indexes[i]);
            expected[ids[i]] = indexes[i];
            check(queue.size() <= 4);               // never more than one entry per distinct id
        }
        int[] applied = new int[256];
        java.util.Arrays.fill(applied, -1);
        int[] entry;
        int guard = 0;
        while ((entry = queue.next(first, second)) != null) {
            check(entry[0] == first || entry[0] == second);   // only ids this pen owns reach the radio
            check(applied[entry[0]] == -1);                   // at most one write per id
            applied[entry[0]] = entry[1];
            check(++guard <= 2);
        }
        check(queue.size() == 0);
        for (int id = 0; id < 256; id++) {
            boolean owned = id == first || id == second;
            check(applied[id] == (owned ? expected[id] : -1));  // the newest request per owned id wins
        }
    }

    public static void main(String[] args) {
        int[] ids = new int[6], indexes = new int[6];
        for (int length = 0; length <= 6; length++) {
            long total = 1;
            for (int i = 0; i < length; i++) total *= 16;     // 4 ids x 4 indexes per request
            for (long code = 0; code < total; code++) {
                long rest = code;
                for (int i = 0; i < length; i++) {
                    int symbol = (int) (rest % 16); rest /= 16;
                    ids[i] = symbol / 4; indexes[i] = symbol % 4;
                }
                run(ids, indexes, length, 1, 2);
            }
        }
        // A stale entry for an id from an earlier session is dropped, not written.
        PenFrequencyRequests queue = new PenFrequencyRequests();
        queue.put(7, 1); queue.put(200, 3);
        check(queue.next(0, 1) == null && queue.size() == 0);
        // Burst far beyond the old eight-entry limit stays bounded and keeps the newest value.
        for (int i = 0; i < 1000; i++) queue.put(1, i & 3);
        check(queue.size() == 1);
        int[] last = queue.next(0, 1);
        check(last[0] == 1 && last[1] == (999 & 3));
        queue.put(0, 2); queue.clear();
        check(queue.size() == 0 && queue.next(0, 1) == null);
        System.out.println("PASS " + checks + " frequency queue checks");
    }
}
