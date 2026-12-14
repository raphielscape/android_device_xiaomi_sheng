// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.dolby;

import android.os.Bundle;
import androidx.preference.Preference;
import androidx.preference.PreferenceCategory;
import androidx.preference.PreferenceScreen;
import com.android.settingslib.widget.SettingsBasePreferenceFragment;
import com.android.settingslib.widget.SliderPreference;
import java.util.Arrays;

/** Custom EQ page: one slider per band. The activity closes it when the EQ handle changes. */
public final class AtmosEqualizer extends SettingsBasePreferenceFragment {
    private SliderPreference[] sliders = new SliderPreference[0];
    private int builtPreset = Integer.MIN_VALUE, builtMin = Integer.MIN_VALUE, builtMax = Integer.MIN_VALUE;
    private int[] builtFrequencies = new int[0];

    @Override public void onCreatePreferences(Bundle state, String rootKey) {
        setPreferenceScreen(getPreferenceManager().createPreferenceScreen(requireContext()));
    }

    @Override public void onResume() {
        super.onResume();
        AtmosActivity host = (AtmosActivity) requireActivity();
        host.setTitle(R.string.tone_editor_eq);
        host.update();
    }

    /** Rebuilds the bands when the curve shape changes, otherwise moves the sliders. */
    void render(ShengTone.State state, boolean dolby, boolean xiaomi) {
        PreferenceScreen screen = getPreferenceScreen();
        if (screen == null || state == null) return;
        if (builtPreset != state.preset || builtMin != state.minLevel || builtMax != state.maxLevel
                || !Arrays.equals(builtFrequencies, state.frequenciesHz)) {
            builtPreset = state.preset;
            builtMin = state.minLevel;
            builtMax = state.maxLevel;
            builtFrequencies = state.frequenciesHz.clone();
            screen.removeAll();
            PreferenceCategory bands = new PreferenceCategory(requireContext());
            bands.setKey("bands");
            screen.addPreference(bands);
            sliders = new SliderPreference[state.frequenciesHz.length];
            for (int band = 0; band < sliders.length; band++) {
                SliderPreference slider = new SliderPreference(requireContext());
                slider.setKey("band" + band);
                slider.setPersistent(false);
                slider.setTitle(getString(R.string.system_eq_frequency, state.frequenciesHz[band]));
                slider.setMin(0);
                slider.setMax(state.maxLevel - state.minLevel);
                // Dolby stores whole dB; Android exposes millibels.
                slider.setSliderIncrement(dolby ? 100 : 1);
                final int index = band;
                slider.setOnPreferenceChangeListener((p, value) -> {
                    int level = scaleGain(state.minLevel + (Integer) value, state, dolby, xiaomi, false);
                    p.setSummary(getString(R.string.system_eq_gain, level / 100.0));
                    ((AtmosActivity) requireActivity()).setToneBand(index, level);
                    return true;
                });
                bands.addPreference(slider);
                sliders[band] = slider;
            }
            PreferenceCategory actions = new PreferenceCategory(requireContext());
            screen.addPreference(actions);
            Preference flat = new Preference(requireContext());
            flat.setKey("flat");
            flat.setTitle(R.string.tone_editor_flat);
            flat.setOnPreferenceClickListener(p -> {
                ((AtmosActivity) requireActivity()).resetTone();
                return true;
            });
            actions.addPreference(flat);
        }
        for (int band = 0; band < sliders.length && band < state.levels.length; band++) {
            sliders[band].setValue(scaleGain(state.levels[band], state, dolby, xiaomi, true) - state.minLevel);
            sliders[band].setSummary(getString(R.string.system_eq_gain, state.levels[band] / 100.0));
        }
    }

    // Give the sheng speaker EQ more travel in gain around flat, where small edits start. The
    // summary always shows the actual level. The inverse maps a level back to slider travel.
    static int scaleGain(int value, ShengTone.State state, boolean dolby, boolean xiaomi, boolean inverse) {
        if (dolby) return inverse ? value : state.dolbyBandLevel(value);
        if (!xiaomi || value == 0) return value;
        int limit = value < 0 ? -state.minLevel : state.maxLevel;
        if (limit <= 0) return 0;
        double x = Math.min(1.0, (double) Math.abs(value) / limit);
        // Piecewise linear: the first quarter of travel covers half the available gain.
        double y = inverse ? (x <= 0.5 ? x / 2 : 0.25 + (x - 0.5) * 1.5)
                           : (x <= 0.25 ? 2 * x : 0.5 + (x - 0.25) * (2.0 / 3.0));
        return Integer.signum(value) * (int) Math.round(limit * y);
    }
}
