// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.stylus;

import android.content.Context;
import android.provider.Settings;
import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.charset.StandardCharsets;
import org.json.JSONException;
import org.json.JSONObject;

/** Never replay an old enable request when replacing the InputManager lease. */
final class PenInputCutover {
    private PenInputCutover() {}

    static boolean ready(Context context) {
        File directory = context.createDeviceProtectedStorageContext().getFilesDir();
        int boot = Settings.Global.getInt(context.getContentResolver(), Settings.Global.BOOT_COUNT, -1);
        return ready(new File(directory, "pro-input-lease.json"), boot);
    }

    static boolean ready(File legacy, int boot) {
        // Read the legacy backup in place. Do not rename or delete journal data.
        File backup = new File(legacy.getPath() + ".bak");
        File record = Files.notExists(backup.toPath()) ? legacy : backup;
        if (Files.notExists(record.toPath()))
            return Files.notExists(new File(legacy.getPath() + ".new").toPath());
        if (boot < 0) return false;
        try {
            JSONObject saved = new JSONObject(new String(Files.readAllBytes(record.toPath()),
                    StandardCharsets.UTF_8));
            Object recorded = saved.get("boot");
            if (!(recorded instanceof Integer) || (Integer) recorded < 0
                    || !Integer.valueOf(2).equals(saved.get("version"))) return false;
            int entries = saved.getJSONArray("entries").length();
            return (Integer) recorded < boot || ((Integer) recorded == boot && entries == 0);
        } catch (IOException | JSONException error) {
            return false;
        }
    }
}
