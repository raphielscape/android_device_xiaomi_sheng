// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.pen;

import android.app.AlertDialog;
import android.content.Context;
import android.content.res.TypedArray;
import android.graphics.Typeface;
import android.os.Bundle;
import android.os.UserHandle;
import android.view.Gravity;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;
import androidx.preference.Preference;
import com.android.settingslib.widget.SettingsBasePreferenceFragment;
import androidx.preference.PreferenceCategory;
import com.android.settingslib.widget.ActionButtonsPreference;
import com.android.settingslib.widget.LayoutPreference;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.Set;
import org.lineageos.sheng.pen.charge.ChargeStatus;
import org.lineageos.sheng.pen.charge.PenUiMotion;
import org.lineageos.sheng.pen.charge.StockPenArtwork;
import org.lineageos.sheng.pen.charge.WavyChargeView;
import org.lineageos.sheng.pen.controls.PenAppOverrides;
import org.lineageos.sheng.pen.controls.PenControls;
import org.lineageos.sheng.pen.controls.PenControls.Action;
import org.lineageos.sheng.pen.controls.PenControls.Gesture;
import org.lineageos.sheng.pen.controls.PenControlsSettings;
import org.lineageos.sheng.pen.controls.PenMenuApps;
import org.lineageos.sheng.pen.controls.PenMenuEntry;

/** Stylus page. The activity owns Bluetooth and charge reads; this fragment only displays them. */
public final class PenSettingsFragment extends SettingsBasePreferenceFragment {
    private final ArrayList<Runnable> summaries = new ArrayList<>();
    private TextView model, headerConnection, percentage;
    private WavyChargeView wave;
    private int batteryLevel = -1;
    private boolean charging;
    private boolean zh;
    private int user;

    @Override public void onCreatePreferences(Bundle state, String rootKey) {
        setPreferencesFromResource(R.xml.pen_settings, rootKey);
        user = UserHandle.myUserId();
        zh = PenLocale.simplifiedChinese(requireContext());
        LayoutPreference header = new LayoutPreference(requireContext(), header());
        header.setKey("header");
        header.setOrder(-1);
        header.setSelectable(false);
        getPreferenceScreen().addPreference(header);
        ActionButtonsPreference actions = findPreference("actions");
        actions.setButton1Text(R.string.manage_connection)
                .setButton1Icon(R.drawable.ic_bluetooth)
                .setButton1OnClickListener(v -> host().manageConnection())
                .setButton2Text(R.string.refresh)
                .setButton2Icon(R.drawable.ic_refresh)
                .setButton2OnClickListener(v -> host().reload())
                .setButton3Visible(false).setButton4Visible(false);
        buildButtons(findPreference("buttons"));
        host().bind(this);
    }

    @Override public void onResume() {
        super.onResume();
        requireActivity().setTitle(R.string.accessories_title);
        // Another window, component or the menu page may have changed the shortcut settings.
        refreshSummaries();
    }

    @Override public void onDestroy() {
        if (getActivity() instanceof PenSettingsActivity) host().unbind(this);
        super.onDestroy();
    }

    private PenSettingsActivity host() { return (PenSettingsActivity) requireActivity(); }

    /** Applies a status value to its row; the header mirrors connection and battery. */
    void show(String key, CharSequence summary) {
        Preference row = findPreference(key);
        if (row != null) row.setSummary(summary);
        if ("connection".equals(key) && headerConnection != null) PenUiMotion.setText(headerConnection, summary);
        if ("battery".equals(key) && percentage != null) {
            String value = summary == null ? "" : summary.toString();
            PenUiMotion.setText(percentage, value.matches("[0-9]{1,3}%") ? value : "—");
            try {
                batteryLevel = value.matches("[0-9]{1,3}%")
                        ? Integer.parseInt(value.substring(0, value.length() - 1)) : -1;
            } catch (NumberFormatException invalid) { batteryLevel = -1; }
            wave.setLevel(batteryLevel, charging);
        }
    }

    void setModel(String name) { if (model != null) PenUiMotion.setText(model, name); }

    void setCharge(ChargeStatus status) {
        int label;
        switch (status.state) {
            case ACQUIRING: label = R.string.charge_acquiring; break;
            case CHARGING: label = R.string.charging; break;
            case FULL: label = R.string.fully_charged; break;
            case WAITING: label = R.string.charge_attached; break;
            case DETACHED: label = R.string.charge_detached; break;
            case NOT_CHARGING: label = R.string.not_charging; break;
            case MISALIGNED: label = R.string.charge_placement; break;
            default: label = R.string.charge_unknown;
        }
        Preference row = findPreference("charge");
        if (row != null) row.setSummary(label);
        charging = status.charging();
        if (wave != null) wave.setLevel(batteryLevel, charging);
    }

    private View header() {
        Context context = requireContext();
        int ink = themeColor(android.R.attr.textColorPrimary);
        int muted = themeColor(android.R.attr.textColorSecondary);
        int accent = themeColor(android.R.attr.colorAccent);
        int track = context.getColor(android.R.color.system_accent1_100);
        if ((getResources().getConfiguration().uiMode & 0x30) == 0x20)
            track = context.getColor(android.R.color.system_accent1_800);
        LinearLayout column = new LinearLayout(context);
        column.setOrientation(LinearLayout.VERTICAL);
        column.setGravity(Gravity.CENTER_HORIZONTAL);
        column.setPadding(dp(24), dp(8), dp(24), dp(16));
        StockPenArtwork drawing = new StockPenArtwork(context, ink, false);
        drawing.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
        // The artwork scales with its width; keep it the size of a phone-width header.
        column.addView(drawing, new LinearLayout.LayoutParams(dp(360), dp(120)));
        model = text(getString(R.string.focus_pen), 24, ink);
        model.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        column.addView(model);
        headerConnection = text(getString(R.string.reading), 14, muted);
        headerConnection.setPadding(0, dp(4), 0, 0);
        column.addView(headerConnection);
        percentage = text("—", 40, ink);
        percentage.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        percentage.setFontFeatureSettings("tnum");
        percentage.setPadding(0, dp(12), 0, dp(4));
        column.addView(percentage);
        wave = new WavyChargeView(context, accent, track);
        wave.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
        LinearLayout.LayoutParams waveParams = new LinearLayout.LayoutParams(dp(220), dp(20));
        column.addView(wave, waveParams);
        return column;
    }

    private void buildButtons(PreferenceCategory category) {
        Preference intro = new Preference(requireContext());
        intro.setSummary(R.string.buttons_summary);
        intro.setSelectable(false);
        category.addPreference(intro);
        for (Gesture gesture : Gesture.values()) {
            if (gesture.longPress()) continue;
            Preference row = new Preference(requireContext());
            row.setKey(gesture.key());
            row.setTitle(gesture.title(zh));
            if (gesture == Gesture.SLIDE_UP || gesture == Gesture.SLIDE_DOWN) {
                row.setSummary(gesture == Gesture.SLIDE_UP ? R.string.scroll_up : R.string.scroll_down);
                row.setSelectable(false);
            } else {
                row.setOnPreferenceClickListener(p -> { chooseAction(gesture); return true; });
                summaries.add(() -> row.setSummary(
                        PenControlsSettings.action(requireContext(), gesture, user).title(zh)));
            }
            category.addPreference(row);
        }
        Preference menu = new Preference(requireContext());
        menu.setKey("menu");
        menu.setTitle(R.string.menu_title);
        menu.setOnPreferenceClickListener(p -> {
            host().openMenu();
            return true;
        });
        summaries.add(() -> menu.setSummary(getString(R.string.menu_count, PenMenuEntry.read(
                PenControlsSettings.read(requireContext(), PenControls.MENU, user)).length)));
        category.addPreference(menu);
        Preference overrides = new Preference(requireContext());
        overrides.setKey("overrides");
        overrides.setTitle(R.string.overrides_title);
        overrides.setOnPreferenceClickListener(p -> { chooseAppOverrides(); return true; });
        summaries.add(() -> overrides.setSummary(getString(R.string.overrides_count, PenAppOverrides.read(
                PenControlsSettings.read(requireContext(), PenControls.APP_OVERRIDES, user)).size())));
        category.addPreference(overrides);
        Preference hint = new Preference(requireContext());
        hint.setSummary(R.string.overrides_hint);
        hint.setSelectable(false);
        category.addPreference(hint);
        refreshSummaries();
    }

    private void refreshSummaries() { for (Runnable update : summaries) update.run(); }

    private void chooseAction(Gesture gesture) {
        Action[] actions = Action.values();
        String[] labels = new String[actions.length];
        Action current = PenControlsSettings.action(requireContext(), gesture, user);
        int checked = 0;
        for (int i = 0; i < actions.length; i++) {
            labels[i] = actions[i].title(zh);
            if (actions[i] == current) checked = i;
        }
        new AlertDialog.Builder(requireActivity()).setTitle(gesture.title(zh))
                .setSingleChoiceItems(labels, checked, (dialog, index) -> {
                    save(gesture.key(), actions[index].name());
                    dialog.dismiss();
                }).setNegativeButton(android.R.string.cancel, null).show();
    }

    private void chooseAppOverrides() {
        Set<String> selected = PenAppOverrides.read(
                PenControlsSettings.read(requireContext(), PenControls.APP_OVERRIDES, user));
        LinkedHashMap<String, String> apps = new LinkedHashMap<>();
        try {
            for (android.content.pm.LauncherActivityInfo info : PenMenuApps.list(requireContext(), user))
                apps.putIfAbsent(info.getComponentName().getPackageName(), info.getLabel().toString());
        } catch (RuntimeException error) {
            Toast.makeText(requireContext(), R.string.load_apps_failed, Toast.LENGTH_SHORT).show();
            return;
        }
        for (String name : selected) apps.putIfAbsent(name, name);
        String[] packages = apps.keySet().toArray(new String[0]);
        String[] labels = new String[packages.length];
        boolean[] checked = new boolean[packages.length];
        for (int index = 0; index < packages.length; index++) {
            labels[index] = apps.get(packages[index]) + "\n" + packages[index];
            checked[index] = selected.contains(packages[index]);
        }
        new AlertDialog.Builder(requireActivity()).setTitle(R.string.overrides_title)
                .setMultiChoiceItems(labels, checked, (dialog, index, enabled) -> {
                    if (enabled) selected.add(packages[index]); else selected.remove(packages[index]);
                }).setPositiveButton(android.R.string.ok, (dialog, which) ->
                    save(PenControls.APP_OVERRIDES, PenAppOverrides.write(selected)))
                .setNegativeButton(android.R.string.cancel, null).show();
    }

    private void save(String key, String value) {
        try {
            if (!PenControlsSettings.write(requireContext(), key, value))
                throw new IllegalStateException("Settings rejected value");
            refreshSummaries();
        } catch (RuntimeException error) {
            Toast.makeText(requireContext(), R.string.save_failed, Toast.LENGTH_SHORT).show();
        }
    }

    private int themeColor(int attribute) {
        TypedArray values = requireContext().obtainStyledAttributes(new int[]{attribute});
        try { return values.getColor(0, 0xFF808080); } finally { values.recycle(); }
    }

    private TextView text(String value, int size, int color) {
        TextView view = new TextView(requireContext());
        view.setText(value);
        view.setTextSize(size);
        view.setTextColor(color);
        view.setGravity(Gravity.CENTER_HORIZONTAL);
        return view;
    }

    private int dp(float value) { return Math.round(value * getResources().getDisplayMetrics().density); }
}
