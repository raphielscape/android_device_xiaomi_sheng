package org.lineageos.sheng.usbpower;

import android.app.NotificationManager;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.hardware.usb.UsbManager;
import android.hardware.usb.UsbPort;
import android.hardware.usb.UsbPortStatus;
import android.util.Log;

/**
 * A manifest receiver refreshes the Battery page switch on USB changes without a permanent
 * background service. Android's own USB notification already says whether the tablet is charging
 * or supplying power, so this app posts none.
 */
public final class UsbPowerReceiver extends BroadcastReceiver {
    // Channel and id of the notification that earlier versions posted.
    private static final String OLD_CHANNEL = "usb_power";
    private static final int OLD_NOTIFICATION = 1;

    static UsbPort connectedPort(Context context) {
        UsbManager manager = context.getSystemService(UsbManager.class);
        if (manager != null) for (UsbPort port : manager.getPorts()) {
            UsbPortStatus status = port.getStatus();
            if (status != null && status.isConnected()) return port;
        }
        return null;
    }

    @Override public void onReceive(Context context, Intent intent) {
        if (Intent.ACTION_MY_PACKAGE_REPLACED.equals(intent.getAction())
                || Intent.ACTION_BOOT_COMPLETED.equals(intent.getAction())) {
            removeOldNotification(context);
        }
        update(context);
    }

    static void update(Context context) {
        UsbPowerProvider.notifyStateChanged(context);
    }

    private static void removeOldNotification(Context context) {
        try {
            NotificationManager manager = context.getSystemService(NotificationManager.class);
            if (manager == null) return;
            manager.cancel(OLD_NOTIFICATION);
            manager.deleteNotificationChannel(OLD_CHANNEL);
        } catch (RuntimeException e) {
            Log.e("ShengUsbPower", "Cannot remove the old USB notification", e);
        }
    }
}
