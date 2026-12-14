package org.lineageos.sheng.batterymodes;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import java.util.ArrayList;

public final class ModeProvider extends ContentProvider {
    private static final String PREFIX = "com.android.settings.";
    private static final String URI = "content://org.lineageos.sheng.batterymodes.settings";
    private static final String KEY = "sheng_full_charge";
    private static final String HEALTH_KEY = "sheng_battery_health";

    @Override public boolean onCreate() { return true; }

    @Override public Bundle call(String method, String arg, Bundle extras) {
        getContext().enforceCallingOrSelfPermission("android.permission.WRITE_SECURE_SETTINGS", method);
        if (android.os.UserHandle.myUserId() != 0) return null;
        String key = extras == null ? null : extras.getString(PREFIX + "keyhint");
        Bundle result = new Bundle();
        if ("getEntryData".equals(method) || "getSwitchData".equals(method)) {
            if (key != null && !KEY.equals(key) && !HEALTH_KEY.equals(key)) return null;
            Bundle full = entry(KEY, R.string.full);
            Bundle health = entry(HEALTH_KEY, R.string.health);
            if (KEY.equals(key)) return full;
            if (HEALTH_KEY.equals(key)) return health;
            ArrayList<Bundle> entries = new ArrayList<>();
            entries.add(full);
            entries.add(health);
            result.putParcelableArrayList("entry_data", entries);
            result.putParcelableArrayList("switch_data", entries);
            return result;
        }
        if (!KEY.equals(key) && !HEALTH_KEY.equals(key)) return null;
        boolean isHealth = HEALTH_KEY.equals(key);
        Modes modes = (Modes) getContext().getApplicationContext();
        switch (method) {
            case "isChecked":
                result.putBoolean("checked_state", isHealth ? modes.health() : modes.full());
                break;
            case "getDynamicSummary":
                result.putString(PREFIX + "summary",
                        getContext().getString(isHealth ? R.string.health_summary : R.string.full_summary));
                break;
            case "onCheckedChanged":
                boolean checked = extras.getBoolean("checked_state");
                boolean ok = extras.containsKey("checked_state")
                        && (isHealth ? modes.changeHealth(checked) : modes.changeFull(checked));
                result.putBoolean("set_checked_error", !ok);
                if (!ok) {
                    result.putString("set_checked_error_message",
                            getContext().getString(isHealth ? R.string.health_error : R.string.error));
                }
                getContext().getContentResolver().notifyChange(Uri.parse(URI + "/isChecked/" + key), null);
                break;
            default: return null;
        }
        return result;
    }

    private Bundle entry(String key, int title) {
        Bundle entry = new Bundle();
        entry.putString(PREFIX + "category", PREFIX + "category.ia.battery");
        entry.putString(PREFIX + "keyhint", key);
        entry.putString(PREFIX + "title", getContext().getString(title));
        entry.putString(PREFIX + "group_key", "percentage_category");
        entry.putString(PREFIX + "switch_uri", URI);
        entry.putString(PREFIX + "summary_uri", URI);
        return entry;
    }
    @Override public Cursor query(Uri u, String[] p, String s, String[] a, String o) { throw new UnsupportedOperationException(); }
    @Override public String getType(Uri u) { return null; }
    @Override public Uri insert(Uri u, ContentValues v) { throw new UnsupportedOperationException(); }
    @Override public int delete(Uri u, String s, String[] a) { throw new UnsupportedOperationException(); }
    @Override public int update(Uri u, ContentValues v, String s, String[] a) { throw new UnsupportedOperationException(); }
}
