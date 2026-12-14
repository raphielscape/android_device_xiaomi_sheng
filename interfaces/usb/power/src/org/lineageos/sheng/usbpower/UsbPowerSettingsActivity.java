// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.usbpower;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.os.Bundle;

/**
 * Long-press target of the tile. The USB power switch lives in Settings > Battery, so open
 * that page instead of the App info screen that SystemUI shows by default.
 */
public final class UsbPowerSettingsActivity extends Activity {
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        try {
            startActivity(new Intent(Intent.ACTION_POWER_USAGE_SUMMARY)
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
        } catch (ActivityNotFoundException missing) {
            // Nothing else shows this setting; closing is the only option.
        }
        finish();
    }
}
