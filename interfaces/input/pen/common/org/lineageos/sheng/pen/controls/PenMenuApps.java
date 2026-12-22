// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.pen.controls;

import android.content.ComponentName;
import android.content.Context;
import android.content.pm.LauncherActivityInfo;
import android.content.pm.LauncherApps;
import android.os.UserHandle;

/** Resolve against the selected Android user's launchable activities, including enabled state. */
public final class PenMenuApps {
    private PenMenuApps() {}
    public static LauncherActivityInfo resolve(Context context, PenMenuEntry item, int user) {
        if (item.component == null) return null;
        ComponentName component = ComponentName.unflattenFromString(item.component);
        LauncherApps launcher = context.getSystemService(LauncherApps.class);
        if (component == null || launcher == null || !launcher.isActivityEnabled(component, UserHandle.of(user))) return null;
        for (LauncherActivityInfo info : launcher.getActivityList(component.getPackageName(), UserHandle.of(user)))
            if (component.equals(info.getComponentName())) return info;
        return null;
    }
    public static void launch(Context context, PenMenuEntry item, int user) {
        LauncherActivityInfo info = resolve(context, item, user);
        if (info == null) throw new IllegalStateException("Selected launcher activity is unavailable");
        context.getSystemService(LauncherApps.class).startMainActivity(info.getComponentName(), UserHandle.of(user), null, null);
    }
}
