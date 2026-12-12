// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.stylus;

import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.Map;

/**
 * Pending panel frequency requests, one per pen id. A later request for the same id replaces the
 * earlier one, because writing the older index first and the newer one second ends in the same
 * radio state. The queue is therefore bounded by the number of ids and cannot overflow.
 */
final class PenFrequencyRequests {
    private final LinkedHashMap<Integer, Integer> latest = new LinkedHashMap<>();

    void put(int id, int index) {
        latest.remove(id);          // the newest request moves to the back
        latest.put(id, index);
    }

    int size() { return latest.size(); }

    void clear() { latest.clear(); }

    /**
     * Removes and returns the oldest request as {id, index}. Requests for ids this pen does not
     * own are dropped: they come from an earlier session or from a stale panel event.
     */
    int[] next(int firstId, int secondId) {
        Iterator<Map.Entry<Integer, Integer>> it = latest.entrySet().iterator();
        while (it.hasNext()) {
            Map.Entry<Integer, Integer> entry = it.next();
            it.remove();
            int id = entry.getKey();
            if (id == firstId || id == secondId) return new int[] {id, entry.getValue()};
        }
        return null;
    }
}
