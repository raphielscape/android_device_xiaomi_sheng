// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.dolby;

import android.content.Context;
import android.os.Bundle;
import androidx.preference.PreferenceViewHolder;
import androidx.preference.Preference;
import androidx.preference.PreferenceCategory;
import androidx.preference.PreferenceScreen;
import com.android.settingslib.widget.SettingsBasePreferenceFragment;
import com.android.settingslib.widget.SliderPreference;
import java.util.Arrays;

/** Custom EQ page: one slider per band. The activity closes it when the EQ handle changes. */
public final class AtmosEqualizer extends SettingsBasePreferenceFragment {
    /** A gain band: a centered slider (0 dB in the middle), as Material advises for ranges around zero. */
    static final class BandSlider extends SliderPreference {
        private boolean centered;
        BandSlider(Context context) { super(context); }
        void setCentered(boolean value) { centered = value; }
        @Override public void onBindViewHolder(PreferenceViewHolder holder) {
            super.onBindViewHolder(holder);
            if (getSlider() != null) getSlider().setCentered(centered);
        }
    }

    private SliderPreference[] sliders = new SliderPreference[0];
    private Preference style;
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
            // Presets sit above the bands; editing a band turns the style into Custom.
            PreferenceCategory presets = new PreferenceCategory(requireContext());
            screen.addPreference(presets);
            style = new Preference(requireContext());
            style.setKey("style");
            style.setTitle(dolby ? R.string.equalizer : R.string.system_eq_style);
            style.setOnPreferenceClickListener(p -> {
                ((AtmosActivity) requireActivity()).openToneStyles();
                return true;
            });
            presets.addPreference(style);
            PreferenceCategory bands = new PreferenceCategory(requireContext());
            bands.setKey("bands");
            screen.addPreference(bands);
            sliders = new SliderPreference[state.frequenciesHz.length];
            for (int band = 0; band < sliders.length; band++) {
                BandSlider slider = new BandSlider(requireContext());
                slider.setKey("band" + band);
                slider.setPersistent(false);
                slider.setTitle(getString(R.string.system_eq_frequency, state.frequenciesHz[band]));
                slider.setMin(0);
                slider.setMax(state.maxLevel - state.minLevel);
                // Dolby stores whole dB; Android exposes millibels.
                slider.setSliderIncrement(dolby ? 100 : 1);
                // Snap to whole dB but hide the stops: 31 dots on one track read as noise.
                slider.setTickVisible(false);
                // 0 dB sits in the middle only when the range is symmetric.
                slider.setCentered(state.minLevel == -state.maxLevel);
                // Show the gain while dragging, since the finger hides the handle.
                slider.setShowSliderValue(true);
                slider.setLabelFormater(value -> getString(R.string.system_eq_gain,
                        scaleGain(state.minLevel + Math.round(value), state, dolby, xiaomi, false) / 100.0));
                slider.setHapticFeedbackMode(dolby ? SliderPreference.HAPTIC_FEEDBACK_MODE_ON_TICKS
                        : SliderPreference.HAPTIC_FEEDBACK_MODE_ON_ENDS);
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
        if (style != null) style.setSummary(((AtmosActivity) requireActivity()).styleName(state));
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
