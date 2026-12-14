// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.pen;

import android.os.Bundle;
import com.android.settingslib.collapsingtoolbar.CollapsingToolbarBaseActivity;

/** Keyboard backlight and touchpad page, also opened from Advanced keyboard settings. */
public final class KeyboardSettingsActivity extends CollapsingToolbarBaseActivity {
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        setTitle(R.string.accessories_keyboard);
        if (state == null) {
            getSupportFragmentManager().beginTransaction().setReorderingAllowed(true)
                    .replace(com.android.settingslib.collapsingtoolbar.R.id.content_frame,
                            new KeyboardSettingsFragment())
                    .commit();
        }
    }
}
