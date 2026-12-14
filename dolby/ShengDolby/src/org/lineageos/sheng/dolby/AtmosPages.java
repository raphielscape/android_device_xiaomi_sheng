// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.dolby;

import android.os.Bundle;
import com.android.settingslib.widget.SettingsBasePreferenceFragment;

/** SettingsLib pages of the sound effects activity. The activity owns all controller state. */
public final class AtmosPages {
    private AtmosPages() {}

    abstract static class Page extends SettingsBasePreferenceFragment {
        abstract int layout();
        abstract int title();

        @Override public void onCreatePreferences(Bundle state, String rootKey) {
            setPreferencesFromResource(layout(), rootKey);
            bindPreferences((AtmosActivity) requireActivity());
        }

        void bindPreferences(AtmosActivity host) {}

        @Override public void onResume() {
            super.onResume();
            AtmosActivity host = (AtmosActivity) requireActivity();
            host.setTitle(title());
            host.update();
        }
    }

    public static final class Home extends Page {
        @Override int layout() { return R.xml.atmos_home; }
        @Override int title() { return R.string.sound_effects_title; }
        @Override void bindPreferences(AtmosActivity host) {
            findPreference("effect").setOnPreferenceClickListener(p -> { host.openEffectPicker(); return true; });
            findPreference("scene").setOnPreferenceClickListener(p -> { host.openSceneChoices(); return true; });
            findPreference("eq").setOnPreferenceClickListener(p -> { host.openToneStyles(); return true; });
            findPreference("tuning").setOnPreferenceClickListener(p -> { host.openTuning(); return true; });
        }
    }

    public static final class Tuning extends Page {
        @Override int layout() { return R.xml.atmos_tuning; }
        @Override int title() { return R.string.sound_tuning; }
        @Override void bindPreferences(AtmosActivity host) {
            findPreference("tone").setOnPreferenceClickListener(p -> { host.showToneDialog(); return true; });
            findPreference("dialog").setOnPreferenceChangeListener((p, value) -> {
                host.setDialogEnhancement(Boolean.TRUE.equals(value));
                return true;
            });
            findPreference("amount").setOnPreferenceChangeListener((p, value) -> {
                host.setDialogAmount((Integer) value);
                return true;
            });
            findPreference("reset").setOnPreferenceClickListener(p -> { host.confirmReset(); return true; });
        }
    }
}
