// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.dolby;

import android.app.AlertDialog;
import android.content.Context;
import android.content.res.Configuration;
import android.graphics.drawable.Icon;
import android.service.quicksettings.Tile;
import android.service.quicksettings.TileService;
import android.view.ContextThemeWrapper;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ArrayAdapter;
import android.widget.CheckedTextView;
import android.widget.ListView;

/**
 * Sound effect shortcut. The tile shows the applied effect; a tap opens the effect list.
 * SystemUI routes long presses to the QS_TILE_PREFERENCES activity.
 */
public final class DolbyTileService extends TileService {
    private enum Choice {
        DOLBY(MiSoundAudition.DOLBY, R.string.app_name),
        XIAOMI(MiSoundAudition.XIAOMI, R.string.effect_xiaomi),
        HARMAN(MiSoundAudition.HARMAN, R.string.effect_harman),
        VIPER(MiSoundAudition.VIPER, R.string.effect_viper),
        HISTEN(MiSoundAudition.HISTEN, R.string.effect_histen),
        OREALITY(MiSoundAudition.OREALITY, R.string.effect_oreality),
        BOSE(MiSoundAudition.BOSE, R.string.effect_bose),
        // The settings page offers Off as well; it also cancels an unavailable routed effect.
        OFF(MiSoundAudition.OFF, R.string.effect_off);

        final int effect;
        final int title;

        Choice(int effect, int title) {
            this.effect = effect;
            this.title = title;
        }

        int hint(AtmosApplication controller) {
            switch (this) {
                case HARMAN: return controller.harmanRouteHint();
                case VIPER: return controller.viperRouteHint();
                case HISTEN: return controller.histenRouteHint();
                case OREALITY: return controller.oRealityRouteHint();
                case BOSE: return controller.boseAvailabilityHint();
                default: return 0;
            }
        }

        static Choice of(int effect) {
            for (Choice choice : values()) if (choice.effect == effect) return choice;
            return null;
        }
    }

    private AlertDialog picker;
    private int pickerNightMode;
    private AtmosApplication controller;
    private boolean listening;
    private final java.util.function.Consumer<AtmosApplication.State> tileListener = state -> render();

    @Override public void onCreate() {
        super.onCreate();
        controller = (AtmosApplication) ((CompatibilityApplication) getApplication()).controller();
    }

    @Override public void onStartListening() {
        super.onStartListening();
        if (controller != null && !listening) {
            controller.addListener(tileListener);
            listening = true;
        }
        render();
    }

    @Override public void onStopListening() {
        if (listening) controller.removeListener(tileListener);
        listening = false;
        super.onStopListening();
    }

    /** Active while an effect processes audio; the subtitle names it. */
    private void render() {
        Tile tile = getQsTile();
        if (tile == null) return;
        tile.setLabel(getString(R.string.sound_effects_title));
        tile.setIcon(Icon.createWithResource(this, R.drawable.ic_sound_effects));
        if (controller == null) {
            tile.setState(Tile.STATE_UNAVAILABLE);
            tile.setSubtitle(null);
        } else {
            AtmosApplication.State state = controller.getState();
            Choice selected = Choice.of(state.selectedEffect);
            boolean on = state.ready && !state.failed && selected != null && selected != Choice.OFF;
            tile.setState(on ? Tile.STATE_ACTIVE : Tile.STATE_INACTIVE);
            tile.setSubtitle(getString(!state.ready ? R.string.tile_waiting
                    : state.failed ? R.string.tile_failed
                    : selected == null ? R.string.effect_off : selected.title));
        }
        tile.setContentDescription(tile.getSubtitle() == null ? tile.getLabel()
                : tile.getLabel() + ", " + tile.getSubtitle());
        tile.updateTile();
    }

    @Override public void onClick() {
        super.onClick();
        if (controller == null) return;
        // A dialog shown under the lock screen is not visible.
        if (isLocked()) unlockAndRun(this::showPicker);
        else showPicker();
    }

    private void showPicker() {
        if (picker != null) return;
        // The same expressive dialog style as the sound effects page.
        Context themed = new ContextThemeWrapper(this, R.style.Theme_SubSettingsBase_Expressive);
        ChoiceAdapter choices = new ChoiceAdapter(themed);
        AlertDialog dialog = new AlertDialog.Builder(themed).setTitle(R.string.select_effect)
                .setSingleChoiceItems(choices, -1, (d, position) -> {
                    Choice choice = choices.getItem(position);
                    if (!choices.isEnabled(position)) {
                        choices.refresh(((AlertDialog) d).getListView());
                        return;
                    }
                    if (controller.getState().selectedEffect != choice.effect
                            || controller.getState().failed) {
                        controller.setSelectedEffect(choice.effect);
                    }
                    d.dismiss();
                })
                .setNegativeButton(android.R.string.cancel, null)
                .create();
        picker = dialog;
        java.util.function.Consumer<AtmosApplication.State> listener = state ->
                choices.refresh(dialog.getListView());
        dialog.setOnDismissListener(d -> {
            controller.removeListener(listener);
            picker = null;
        });
        showDialog(dialog);
        pickerNightMode = nightMode(getResources().getConfiguration());
        controller.addListener(listener);
        choices.refresh(dialog.getListView());
    }

    private static int nightMode(Configuration config) {
        return config.uiMode & Configuration.UI_MODE_NIGHT_MASK;
    }

    @Override public void onConfigurationChanged(Configuration config) {
        super.onConfigurationChanged(config);
        // The dialog keeps the colours it was created with; close it rather than show a
        // light dialog in dark mode. The tile reopens it with the new theme.
        if (picker != null && picker.isShowing() && nightMode(config) != pickerNightMode) picker.dismiss();
    }

    private final class ChoiceAdapter extends ArrayAdapter<Choice> {
        ChoiceAdapter(Context context) {
            super(context, android.R.layout.select_dialog_singlechoice, Choice.values());
        }

        @Override public boolean areAllItemsEnabled() { return false; }

        @Override public boolean isEnabled(int position) {
            return getItem(position).hint(controller) == 0;
        }

        @Override public View getView(int position, View recycled, ViewGroup parent) {
            CheckedTextView row = (CheckedTextView) super.getView(position, recycled, parent);
            Choice choice = getItem(position);
            int hint = choice.hint(controller);
            String title = getString(choice.title);
            AtmosApplication.State state = controller.getState();
            if (hint != 0) title = getString(hint, title);
            else if (choice == Choice.HISTEN && state.selectedEffect == choice.effect
                    && state.histen != HistenStatus.ACTIVE) {
                title = getString(R.string.histen_picker_status, title,
                        getString(MiSoundAudition.histenMessage(state.histen)));
            }
            row.setText(title);
            row.setEnabled(hint == 0);
            return row;
        }

        void refresh(ListView list) {
            AtmosApplication.State state = controller.getState();
            list.clearChoices();
            for (int i = 0; i < getCount(); i++) {
                Choice choice = getItem(i);
                if (state.ready && !state.failed && state.selectedEffect == choice.effect && isEnabled(i)
                        && (choice != Choice.HISTEN || state.histen == HistenStatus.ACTIVE)) {
                    list.setItemChecked(i, true);
                    break;
                }
            }
            notifyDataSetChanged();
        }
    }

    @Override public void onDestroy() {
        if (picker != null) picker.dismiss();
        if (listening) controller.removeListener(tileListener);
        listening = false;
        super.onDestroy();
    }
}
