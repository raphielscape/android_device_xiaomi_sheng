// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.dolby;

import android.app.AlertDialog;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ArrayAdapter;
import androidx.fragment.app.Fragment;
import androidx.fragment.app.FragmentManager;
import androidx.preference.Preference;
import androidx.preference.SwitchPreferenceCompat;
import com.android.settingslib.collapsingtoolbar.CollapsingToolbarBaseActivity;
import com.android.settingslib.widget.SliderPreference;

/** Sound effects pages on SettingsLib expressive. All controller state and rules live here. */
public final class AtmosActivity extends CollapsingToolbarBaseActivity {
    private static final String HOME = "home", TUNING = "tuning", EQUALIZER = "equalizer";
    private static final String EQ_ATTACHMENT = "eq_attachment";
    private final Handler handler = new Handler(Looper.getMainLooper());
    private static final int[] modes = {0, 1, 2, 8};
    private final int[] modeLabels = {R.string.dynamic, R.string.movie, R.string.music, R.string.voice};
    private static final int[] EFFECT_TITLES = {R.string.effect_off, R.string.effect_xiaomi,
            R.string.effect_harman, R.string.app_name, R.string.effect_oreality, R.string.effect_histen,
            R.string.effect_viper, R.string.effect_bose};
    private static final int[] CURE_PRESETS = {R.string.cure_preset_one, R.string.cure_preset_two, R.string.cure_preset_three};
    // K90 Classic speaker DAP programs, in controller ID order (not separate effects).
    private static final int[] BOSE_PROGRAMS = {R.string.bose_default, R.string.bose_bass, R.string.bose_clear_voice};
    private static final int[] SCENE_IDS = {AtmosApplication.SCENE_AUTO, AtmosApplication.SCENE_MUSIC, AtmosApplication.SCENE_MOVIE};
    private static final int[] SCENE_LABELS = {R.string.scene_auto, R.string.music, R.string.movie};

    private AtmosApplication controller;
    private MiSoundAudition audition;
    private int checkedEffect = MiSoundAudition.UNKNOWN;
    private String statusText = "";
    private boolean statusVisible;
    private AlertDialog selectionPage, effectPicker, curePresets, bosePrograms, profilePage, resetPrompt;
    private int pickerHint, pickerHarmanHint, pickerHistenHint, pickerViperHint, pickerBoseHint, pickerSelection;
    private HistenStatus pickerHistenStatus;
    private ViperCure.Selection shownCure;
    private int shownBoseProgram = -1, shownProfile = -1;
    private long eqAttachment = -1;
    private long seen = -1;
    private final Runnable refresh = new Runnable() {
        @Override public void run() {
            if (checkedEffect == MiSoundAudition.XIAOMI) controller.refreshSpeakerScene();
            if (audition != null) audition.refreshBoseAvailability();
            if (seen != controller.getState().version
                    || (checkedEffect == MiSoundAudition.BOSE && shownBoseProgram != currentBoseProgram())) update();
            if (effectPicker != null && effectPicker.isShowing()
                    && (pickerHint != controller.oRealityRouteHint() || pickerHistenHint != controller.histenRouteHint()
                        || pickerHarmanHint != controller.harmanRouteHint() || pickerViperHint != controller.viperRouteHint()
                        || pickerBoseHint != controller.boseAvailabilityHint()
                        || pickerHistenStatus != controller.getState().histen || pickerSelection != checkedEffect)) {
                effectPicker.dismiss();
                showEffects();
            }
            handler.postDelayed(this, 400);
        }
    };

    @Override public void onCreate(Bundle saved) {
        // The manifest keeps the API 1 theme for the compatibility entry; this page is expressive.
        setTheme(R.style.Theme_SubSettingsBase_Expressive);
        super.onCreate(saved);
        controller = (AtmosApplication) ((CompatibilityApplication) getApplication()).controller();
        setTitle(R.string.sound_effects_title);
        if (saved != null) eqAttachment = saved.getLong(EQ_ATTACHMENT, -1);
        if (saved == null) {
            getSupportFragmentManager().beginTransaction().setReorderingAllowed(true)
                    .replace(com.android.settingslib.collapsingtoolbar.R.id.content_frame, new AtmosPages.Home(), HOME)
                    .commit();
        }
    }

    @Override protected void onSaveInstanceState(Bundle out) {
        super.onSaveInstanceState(out);
        out.putLong(EQ_ATTACHMENT, eqAttachment);
    }

    @Override public void onResume() {
        super.onResume();
        audition = new MiSoundAudition(this, controller, (selected, message) -> {
            checkedEffect = selected;
            statusVisible = selected == MiSoundAudition.UNKNOWN || selected == MiSoundAudition.HISTEN
                    || ((selected == MiSoundAudition.HARMAN || selected == MiSoundAudition.OFF) && controller.harmanStatus() != 0)
                    || controller.getState().cure != null || controller.getState().failed;
            statusText = message;
            update();
        });
        audition.start();
        handler.post(refresh);
    }

    @Override public void onPause() {
        for (AlertDialog open : new AlertDialog[]{selectionPage, resetPrompt}) if (open != null) open.dismiss();
        audition.dismiss();
        audition = null;
        checkedEffect = MiSoundAudition.UNKNOWN;
        handler.removeCallbacks(refresh);
        super.onPause();
    }

    // ---- State ----

    static int profileIndex(int id) {
        for (int i = 0; i < modes.length; i++) if (modes[i] == id) return i;
        return -1;
    }

    static int spatialDetailHint(String key, int routeHint, boolean baseReady) {
        if (routeHint == R.string.spatial_route) return R.string.spatial_route;
        if (routeHint != 0) return R.string.spatial_unavailable;
        if (key == null) return R.string.spatial_route;
        return baseReady ? 0 : R.string.spatial_unavailable;
    }

    private static int sceneIndex(int id) {
        for (int i = 0; i < SCENE_IDS.length; i++) if (SCENE_IDS[i] == id) return i;
        return -1;
    }

    private int currentBoseProgram() {
        AtmosApplication.State state = controller.getState();
        if (checkedEffect != MiSoundAudition.BOSE || state.selectedEffect != MiSoundAudition.BOSE
                || !state.ready || state.failed || controller.boseAvailabilityHint() != 0) return -1;
        int program = controller.getBoseProgram();
        return program >= 0 && program < BOSE_PROGRAMS.length ? program : -1;
    }

    private ShengTone.State currentTone() {
        AtmosApplication.State state = controller.getState();
        if (!state.ready || state.failed || state.selectedEffect != checkedEffect || checkedEffect <= MiSoundAudition.OFF
                || checkedEffect >= EFFECT_TITLES.length) return null;
        return state.tone;
    }

    private boolean dolbyControls(AtmosApplication.State state) {
        return checkedEffect == MiSoundAudition.DOLBY && state.selectedEffect == checkedEffect && state.active
                && state.ready && !state.failed;
    }

    private <T extends Fragment> T page(String tag) {
        @SuppressWarnings("unchecked") T found = (T) getSupportFragmentManager().findFragmentByTag(tag);
        return found;
    }

    private void popToHome() {
        FragmentManager manager = getSupportFragmentManager();
        if (manager.getBackStackEntryCount() > 0 && !manager.isStateSaved())
            manager.popBackStack(null, FragmentManager.POP_BACK_STACK_INCLUSIVE);
    }

    void update() {
        if (controller == null) return;
        AtmosApplication.State state = controller.getState();
        seen = state.version;
        int scene = sceneIndex(state.miScene);
        boolean showScene = scene >= 0 && checkedEffect == MiSoundAudition.XIAOMI && state.selectedEffect == checkedEffect && state.ready;
        int boseProgram = currentBoseProgram();
        if (bosePrograms != null && (boseProgram < 0 || boseProgram != shownBoseProgram)) bosePrograms.dismiss();
        shownBoseProgram = boseProgram;
        ViperCure.Selection cure = checkedEffect == MiSoundAudition.VIPER && state.ready && !state.failed ? state.cure : null;
        if (curePresets != null && cure != shownCure) curePresets.dismiss();
        shownCure = cure;
        boolean dolbySelected = checkedEffect == MiSoundAudition.DOLBY;
        boolean controls = dolbyControls(state);
        if (profilePage != null && (!controls || state.profile != shownProfile)) profilePage.dismiss();
        ShengTone.State tone = currentTone();

        AtmosPages.Home home = page(HOME);
        if (home != null && home.getPreferenceScreen() != null) {
            Preference effect = home.findPreference("effect");
            effect.setSummary(checkedEffect >= 0 && checkedEffect < EFFECT_TITLES.length
                    ? EFFECT_TITLES[checkedEffect] : R.string.waiting);
            Preference status = home.findPreference("status");
            status.setVisible(statusVisible && !statusText.isEmpty());
            status.setSummary(statusText);
            Preference sceneRow = home.findPreference("scene");
            sceneRow.setVisible(showScene || boseProgram >= 0 || cure != null || dolbySelected);
            if (dolbySelected) {
                int index = profileIndex(state.profile);
                sceneRow.setTitle(R.string.sound_mode);
                sceneRow.setSummary(controls && index >= 0 ? modeLabels[index] : R.string.waiting);
            } else if (cure != null) {
                sceneRow.setTitle(R.string.cure_preset);
                sceneRow.setSummary(CURE_PRESETS[cure.strength]);
            } else if (showScene || boseProgram >= 0) {
                sceneRow.setTitle(showScene ? R.string.sound_mode : R.string.bose_program);
                sceneRow.setSummary(showScene ? SCENE_LABELS[scene] : BOSE_PROGRAMS[boseProgram]);
            }
            sceneRow.setEnabled(!dolbySelected || controls);
            Preference eq = home.findPreference("eq");
            eq.setVisible(tone != null || dolbySelected);
            eq.setTitle(dolbySelected ? R.string.equalizer : R.string.system_eq_style);
            eq.setSummary(tone == null ? getString(R.string.eq_route_unavailable) : styleName(tone));
            eq.setEnabled(tone != null);
            Preference tuning = home.findPreference("tuning");
            tuning.setVisible(dolbySelected);
            tuning.setEnabled(controls);
        }

        AtmosEqualizer equalizer = page(EQUALIZER);
        if (equalizer != null && equalizer.isAdded()) {
            // An EQ edit targets one Equalizer handle. Leave the page when that handle goes away.
            if (tone == null || tone.attachment != eqAttachment) popToHome();
            else equalizer.render(tone, dolbySelected, state.selectedEffect == MiSoundAudition.XIAOMI);
        }

        AtmosPages.Tuning tuning = page(TUNING);
        if (tuning != null && tuning.isAdded() && tuning.getPreferenceScreen() != null) {
            if (!controls) {
                if (selectionPage != null) selectionPage.dismiss();
                popToHome();
            } else {
                String[] labels = getResources().getStringArray(R.array.tone_labels);
                tuning.findPreference("tone").setSummary(labels[Math.max(0, Math.min(3, state.ieq))]);
                SwitchPreferenceCompat dialog = tuning.findPreference("dialog");
                dialog.setChecked(state.dialog);
                SliderPreference amount = tuning.findPreference("amount");
                amount.setValue(state.dialogAmount);
                amount.setSummary(getString(R.string.strength_percent, Math.round(state.dialogAmount * 100f / 16)));
                amount.setEnabled(state.dialog);
            }
        }
    }

    String styleName(ShengTone.State tone) {
        return tone.preset >= 0 && tone.preset < tone.presets.length
                ? presetName(tone.presets[tone.preset]) : getString(R.string.custom);
    }

    private String presetName(String name) {
        if (name == null) return "";
        String key = name.trim().toLowerCase(java.util.Locale.ROOT).replace(' ', '_').replace('-', '_');
        int resource;
        switch (key) {
            case "normal": resource = R.string.eq_preset_normal; break;
            case "classical": resource = R.string.eq_preset_classical; break;
            case "dance": resource = R.string.eq_preset_dance; break;
            case "flat": resource = R.string.eq_preset_flat; break;
            case "folk": resource = R.string.eq_preset_folk; break;
            case "heavy_metal": resource = R.string.eq_preset_heavy_metal; break;
            case "hip_hop": resource = R.string.eq_preset_hip_hop; break;
            case "jazz": resource = R.string.eq_preset_jazz; break;
            case "pop": resource = R.string.eq_preset_pop; break;
            case "rock": resource = R.string.eq_preset_rock; break;
            default: return name;
        }
        return getString(resource);
    }

    // ---- Actions from the pages ----

    private void open(Fragment fragment, String tag) {
        getSupportFragmentManager().beginTransaction().setReorderingAllowed(true)
                .replace(com.android.settingslib.collapsingtoolbar.R.id.content_frame, fragment, tag)
                .addToBackStack(tag).commit();
    }

    void openTuning() {
        if (dolbyControls(controller.getState())) open(new AtmosPages.Tuning(), TUNING);
    }

    void openSceneChoices() {
        if (checkedEffect == MiSoundAudition.DOLBY) showProfiles();
        else if (checkedEffect == MiSoundAudition.BOSE) showBosePrograms();
        else if (checkedEffect == MiSoundAudition.VIPER) showCurePresets();
        else if (checkedEffect == MiSoundAudition.XIAOMI) showSceneChoices();
    }

    void openToneStyles() {
        ShengTone.State tone = currentTone();
        if (tone == null) return;
        String[] labels = new String[tone.presets.length + 1];
        labels[0] = getString(R.string.custom);
        for (int i = 0; i < tone.presets.length; i++) labels[i + 1] = presetName(tone.presets[i]);
        openChoices(checkedEffect == MiSoundAudition.DOLBY ? R.string.equalizer : R.string.system_eq_style,
                labels, tone.preset + 1, null, index -> {
                    ShengTone.State latest = currentTone();
                    if (latest == null || latest.attachment != tone.attachment) return;
                    if (index == 0) {
                        eqAttachment = latest.attachment;
                        if (latest.preset != -1) controller.setTonePreset(-1);
                        // The style row on the EQ page opens this list as well; stay on that page.
                        AtmosEqualizer shown = page(EQUALIZER);
                        if (shown == null || !shown.isAdded()) open(new AtmosEqualizer(), EQUALIZER);
                    } else {
                        controller.setTonePreset(index - 1);
                    }
                });
    }

    void setToneBand(int band, int level) {
        ShengTone.State tone = currentTone();
        if (tone != null && tone.attachment == eqAttachment) controller.setToneBand(band, level);
    }

    void resetTone() {
        ShengTone.State tone = currentTone();
        if (tone != null && tone.attachment == eqAttachment) controller.resetTone();
    }

    void setDialogEnhancement(boolean enabled) {
        if (dolbyControls(controller.getState())) controller.setParameter(StockDms.DIALOG, enabled ? 1 : 0);
    }

    void setDialogAmount(int amount) {
        if (dolbyControls(controller.getState())) controller.setParameter(StockDms.DIALOG_AMOUNT, amount);
    }

    void confirmReset() {
        resetPrompt = new AlertDialog.Builder(this).setTitle(R.string.reset_profile)
                .setMessage(R.string.reset_description).setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton(R.string.reset, (popup, which) -> controller.resetProfile()).show();
    }

    void showToneDialog() {
        String[] labels = getResources().getStringArray(R.array.tone_labels);
        openChoices(R.string.dolby_tone, labels, controller.getState().ieq, null,
                index -> controller.setParameter(StockDms.IEQ, index));
    }

    private void showProfiles() {
        if (!dolbyControls(controller.getState())) return;
        shownProfile = controller.getState().profile;
        String[] labels = new String[modeLabels.length];
        for (int i = 0; i < labels.length; i++) labels[i] = getString(modeLabels[i]);
        openChoices(R.string.sound_mode, labels, profileIndex(shownProfile), null,
                i -> controller.setProfile(modes[i]));
        profilePage = selectionPage;
    }

    private void showCurePresets() {
        ViperCure.Selection displayed = shownCure;
        if (displayed == null || controller.getState().cure != displayed) return;
        String[] labels = new String[CURE_PRESETS.length];
        for (int i = 0; i < labels.length; i++) labels[i] = getString(CURE_PRESETS[i]);
        openChoices(R.string.cure_preset, labels, displayed.strength, null, i -> controller.setCureStrength(displayed, i));
        curePresets = selectionPage;
    }

    private void showBosePrograms() {
        int selected = currentBoseProgram();
        if (selected < 0) return;
        String[] labels = new String[BOSE_PROGRAMS.length];
        for (int i = 0; i < labels.length; i++) labels[i] = getString(BOSE_PROGRAMS[i]);
        openChoices(R.string.bose_program, labels, selected, null, i -> {
            if (currentBoseProgram() >= 0) controller.setBoseProgram(i);
        });
        bosePrograms = selectionPage;
    }

    private void showSceneChoices() {
        int selected = sceneIndex(controller.getState().miScene);
        if (selected < 0) return;
        String[] labels = new String[SCENE_IDS.length];
        for (int i = 0; i < labels.length; i++) labels[i] = getString(SCENE_LABELS[i]);
        openChoices(R.string.sound_mode, labels, selected, null, i -> controller.setSpeakerScene(SCENE_IDS[i]));
    }

    void openEffectPicker() {
        controller.requestBoseOfferRefresh();
        showEffects();
    }

    private void showEffects() {
        int[] order = {MiSoundAudition.DOLBY, MiSoundAudition.XIAOMI, MiSoundAudition.HARMAN,
                MiSoundAudition.VIPER, MiSoundAudition.HISTEN, MiSoundAudition.OREALITY, MiSoundAudition.BOSE, MiSoundAudition.OFF};
        String[] names = new String[order.length];
        pickerHint = controller.oRealityRouteHint();
        pickerHarmanHint = controller.harmanRouteHint();
        pickerHistenHint = controller.histenRouteHint();
        pickerViperHint = controller.viperRouteHint();
        pickerBoseHint = controller.boseAvailabilityHint();
        pickerHistenStatus = controller.getState().histen;
        pickerSelection = checkedEffect;
        int checked = -1;
        boolean[] unavailable = new boolean[order.length];
        for (int i = 0; i < order.length; i++) {
            names[i] = getString(EFFECT_TITLES[order[i]]);
            int hint = 0;
            if (order[i] == MiSoundAudition.HARMAN) hint = pickerHarmanHint;
            else if (order[i] == MiSoundAudition.OREALITY) hint = pickerHint;
            else if (order[i] == MiSoundAudition.HISTEN) hint = pickerHistenHint;
            else if (order[i] == MiSoundAudition.VIPER) hint = pickerViperHint;
            else if (order[i] == MiSoundAudition.BOSE) hint = pickerBoseHint;
            if (hint != 0) { unavailable[i] = true; names[i] = getString(hint, names[i]); }
            if (order[i] == MiSoundAudition.BOSE && hint != 0) continue;
            if (order[i] == checkedEffect) {
                if (order[i] == MiSoundAudition.HISTEN && pickerHistenStatus != HistenStatus.ACTIVE) {
                    if (hint == 0) names[i] = getString(R.string.histen_picker_status, names[i],
                            getString(MiSoundAudition.histenMessage(pickerHistenStatus)));
                } else { checked = i; }
            }
        }
        openChoices(R.string.select_effect, names, checked, unavailable, i -> {
            // Off can also cancel a routed effect while its saved route is temporarily unavailable.
            if (audition != null && (order[i] != checkedEffect || order[i] == MiSoundAudition.OFF))
                audition.choose(order[i]);
        });
        effectPicker = selectionPage;
    }

    /** A single-choice dialog, as Settings uses for lists; unavailable rows cannot be chosen. */
    private void openChoices(int title, String[] labels, int selected, boolean[] unavailable,
            java.util.function.IntConsumer onChoice) {
        ArrayAdapter<String> adapter = new ArrayAdapter<String>(this,
                android.R.layout.select_dialog_singlechoice, labels) {
            @Override public boolean areAllItemsEnabled() { return unavailable == null; }
            @Override public boolean isEnabled(int position) {
                return unavailable == null || !unavailable[position];
            }
            @Override public View getView(int position, View convert, ViewGroup parent) {
                View row = super.getView(position, convert, parent);
                row.setEnabled(isEnabled(position));
                return row;
            }
        };
        AlertDialog sheet = new AlertDialog.Builder(this).setTitle(title)
                .setSingleChoiceItems(adapter, selected, (dialog, which) -> {
                    if (unavailable != null && unavailable[which]) return;
                    dialog.dismiss();
                    onChoice.accept(which);
                })
                .setNegativeButton(android.R.string.cancel, null).create();
        selectionPage = sheet;
        sheet.setOnDismissListener(d -> {
            if (selectionPage == sheet) selectionPage = null;
            if (curePresets == sheet) curePresets = null;
            if (bosePrograms == sheet) bosePrograms = null;
            if (profilePage == sheet) profilePage = null;
            if (effectPicker == sheet) effectPicker = null;
        });
        sheet.show();
    }
}
