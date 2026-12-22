// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.stylus;

import android.content.Intent;
import com.helluva.accessory.IPenSettings;

/** The pen page of Settings. */
final class PenSettingsPage {
    private PenSettingsPage() {}

    static Intent intent() {
        return new Intent(IPenSettings.ACTION_PEN_SETTINGS).setPackage("com.android.settings")
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
    }
}
