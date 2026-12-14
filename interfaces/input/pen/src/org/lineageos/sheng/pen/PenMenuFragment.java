// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.pen;

import android.app.AlertDialog;
import android.content.pm.LauncherActivityInfo;
import android.os.Bundle;
import android.os.UserHandle;
import android.text.Editable;
import android.text.TextWatcher;
import android.widget.ArrayAdapter;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.Toast;
import androidx.preference.Preference;
import androidx.preference.PreferenceCategory;
import androidx.preference.PreferenceScreen;
import com.android.settingslib.widget.FooterPreference;
import com.android.settingslib.widget.SettingsBasePreferenceFragment;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;
import org.lineageos.sheng.pen.controls.PenControls;
import org.lineageos.sheng.pen.controls.PenControlsSettings;
import org.lineageos.sheng.pen.controls.PenMenuApps;
import org.lineageos.sheng.pen.controls.PenMenuEntry;

/**
 * Shortcut menu page. Like other Settings pages, each change is saved at once, so rotation and
 * process death keep it. The menu keeps 1 to {@link PenMenuEntry#MAX_ITEMS} entries.
 */
public final class PenMenuFragment extends SettingsBasePreferenceFragment {
    private final int user = UserHandle.myUserId();
    private boolean zh;

    @Override public void onCreatePreferences(Bundle state, String rootKey) {
        setPreferenceScreen(getPreferenceManager().createPreferenceScreen(requireContext()));
        zh = PenLocale.simplifiedChinese(requireContext());
    }

    @Override public void onResume() {
        super.onResume();
        requireActivity().setTitle(R.string.menu_title);
        render();
    }

    private List<PenMenuEntry> items() {
        return new ArrayList<>(Arrays.asList(PenMenuEntry.read(
                PenControlsSettings.read(requireContext(), PenControls.MENU, user))));
    }

    private void render() {
        PreferenceScreen screen = getPreferenceScreen();
        screen.removeAll();
        List<PenMenuEntry> items = items();
        PreferenceCategory list = new PreferenceCategory(requireContext());
        list.setTitle(getString(R.string.menu_items, items.size(), PenMenuEntry.MAX_ITEMS));
        screen.addPreference(list);
        for (int index = 0; index < items.size(); index++) {
            PenMenuEntry entry = items.get(index);
            Preference row = new Preference(requireContext());
            row.setKey("item" + index);
            row.setTitle(PenMenuApps.title(requireContext(), entry, user, zh));
            if (entry.component != null) {
                LauncherActivityInfo app = PenMenuApps.resolve(requireContext(), entry, user);
                row.setIcon(app == null ? requireContext().getPackageManager().getDefaultActivityIcon()
                        : app.getBadgedIcon(0));
            }
            final int position = index;
            row.setOnPreferenceClickListener(p -> { editItem(position); return true; });
            list.addPreference(row);
        }
        PreferenceCategory add = new PreferenceCategory(requireContext());
        screen.addPreference(add);
        boolean room = items.size() < PenMenuEntry.MAX_ITEMS;
        Preference addApp = new Preference(requireContext());
        addApp.setKey("add_app");
        addApp.setTitle(R.string.menu_add_app);
        addApp.setEnabled(room);
        if (!room) addApp.setSummary(R.string.menu_full);
        addApp.setOnPreferenceClickListener(p -> { chooseApp(); return true; });
        add.addPreference(addApp);
        Preference addAction = new Preference(requireContext());
        addAction.setKey("add_action");
        addAction.setTitle(R.string.menu_add_action);
        addAction.setEnabled(room);
        addAction.setOnPreferenceClickListener(p -> { chooseAction(); return true; });
        add.addPreference(addAction);
        FooterPreference help = new FooterPreference(requireContext());
        help.setKey("help");
        help.setTitle(R.string.menu_help);
        screen.addPreference(help);
    }

    /** Move and remove are list actions, so they also work with TalkBack and keys. */
    private void editItem(int index) {
        List<PenMenuEntry> items = items();
        if (index >= items.size()) { render(); return; }
        List<String> labels = new ArrayList<>();
        List<Runnable> actions = new ArrayList<>();
        if (index > 0) {
            labels.add(getString(R.string.menu_move_up));
            actions.add(() -> { java.util.Collections.swap(items, index, index - 1); save(items); });
        }
        if (index + 1 < items.size()) {
            labels.add(getString(R.string.menu_move_down));
            actions.add(() -> { java.util.Collections.swap(items, index, index + 1); save(items); });
        }
        labels.add(getString(R.string.menu_remove));
        actions.add(() -> {
            if (items.size() <= 1) { toast(R.string.menu_keep_one); return; }
            items.remove(index);
            save(items);
        });
        new AlertDialog.Builder(requireActivity())
                .setTitle(PenMenuApps.title(requireContext(), items.get(index), user, zh))
                .setItems(labels.toArray(new String[0]), (dialog, which) -> actions.get(which).run())
                .setNegativeButton(android.R.string.cancel, null).show();
    }

    private void add(PenMenuEntry entry) {
        List<PenMenuEntry> items = items();
        if (items.contains(entry) || items.size() >= PenMenuEntry.MAX_ITEMS) return;
        items.add(entry);
        save(items);
    }

    private void save(List<PenMenuEntry> items) {
        try {
            if (!PenControlsSettings.write(requireContext(), PenControls.MENU, PenMenuEntry.write(items)))
                throw new IllegalStateException("Setting rejected");
        } catch (RuntimeException failure) {
            toast(R.string.save_failed);
        }
        render();
    }

    private void chooseApp() {
        List<PenMenuEntry> items = items();
        List<LauncherActivityInfo> apps = new ArrayList<>();
        try {
            for (LauncherActivityInfo info : PenMenuApps.list(requireContext(), user)) {
                // One activity name the menu format cannot store must not hide the other apps.
                PenMenuEntry entry;
                try {
                    entry = PenMenuEntry.application(info.getComponentName().flattenToString());
                } catch (IllegalArgumentException unsupported) {
                    continue;
                }
                if (!items.contains(entry)) apps.add(info);
            }
        } catch (RuntimeException failure) {
            toast(R.string.load_apps_failed);
            return;
        }
        if (apps.isEmpty()) { toast(R.string.menu_no_apps); return; }
        LinearLayout body = new LinearLayout(requireContext());
        body.setOrientation(LinearLayout.VERTICAL);
        int pad = Math.round(20 * getResources().getDisplayMetrics().density);
        body.setPadding(pad, 0, pad, 0);
        EditText search = new EditText(requireContext());
        search.setSingleLine(true);
        search.setHint(R.string.menu_search);
        body.addView(search);
        List<LauncherActivityInfo> filtered = new ArrayList<>();
        ArrayAdapter<String> labels = new ArrayAdapter<>(requireContext(),
                android.R.layout.simple_list_item_1, new ArrayList<>());
        ListView list = new ListView(requireContext());
        list.setAdapter(labels);
        body.addView(list, new LinearLayout.LayoutParams(-1,
                (int) (getResources().getDisplayMetrics().heightPixels * .4f)));
        Runnable filter = () -> {
            String query = search.getText().toString().trim().toLowerCase(Locale.ROOT);
            filtered.clear();
            labels.clear();
            for (LauncherActivityInfo app : apps) {
                if (app.getLabel().toString().toLowerCase(Locale.ROOT).contains(query)) {
                    filtered.add(app);
                    labels.add(app.getLabel().toString());
                }
            }
            labels.notifyDataSetChanged();
        };
        search.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int start, int count, int after) {}
            @Override public void onTextChanged(CharSequence s, int start, int before, int count) { filter.run(); }
            @Override public void afterTextChanged(Editable s) {}
        });
        AlertDialog picker = new AlertDialog.Builder(requireActivity()).setTitle(R.string.menu_add_app)
                .setView(body).setNegativeButton(android.R.string.cancel, null).create();
        list.setOnItemClickListener((parent, view, index, id) -> {
            add(PenMenuEntry.application(filtered.get(index).getComponentName().flattenToString()));
            picker.dismiss();
        });
        filter.run();
        picker.show();
    }

    private void chooseAction() {
        List<PenMenuEntry> items = items();
        List<PenMenuEntry> choices = new ArrayList<>();
        List<String> labels = new ArrayList<>();
        for (PenControls.Action action : PenControls.Action.values()) {
            if (action == PenControls.Action.NONE || action == PenControls.Action.MENU) continue;
            PenMenuEntry entry = PenMenuEntry.operation(action);
            if (!items.contains(entry)) {
                choices.add(entry);
                labels.add(action.title(zh));
            }
        }
        new AlertDialog.Builder(requireActivity()).setTitle(R.string.menu_add_action)
                .setItems(labels.toArray(new String[0]), (dialog, which) -> add(choices.get(which)))
                .setNegativeButton(android.R.string.cancel, null).show();
    }

    private void toast(int message) {
        Toast.makeText(requireContext(), message, Toast.LENGTH_SHORT).show();
    }
}
