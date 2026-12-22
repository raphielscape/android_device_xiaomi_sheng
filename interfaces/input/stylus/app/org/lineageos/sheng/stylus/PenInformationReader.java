// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.stylus;

import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothGatt;
import android.bluetooth.BluetoothGattCallback;
import android.bluetooth.BluetoothGattCharacteristic;
import android.bluetooth.BluetoothGattService;
import android.bluetooth.BluetoothProfile;
import android.content.Context;
import android.os.Handler;
import android.util.Log;
import java.util.ArrayDeque;
import java.util.UUID;

/**
 * Reads the battery and the firmware revision of the pen one time. It has its own GATT client, so
 * that a failure cannot end the session that the pen needs to write.
 */
final class PenInformationReader extends BluetoothGattCallback {
    interface Listener {
        void onBattery(int level);
        void onFirmware(String revision);
    }

    private static final long TIMEOUT_MS = 15000;
    private static final UUID BATTERY_SERVICE = uuid("180f"), BATTERY_LEVEL = uuid("2a19");
    private static final UUID DEVICE_INFORMATION = uuid("180a"), FIRMWARE_REVISION = uuid("2a26");

    private final Handler handler;
    private final Listener listener;
    private final ArrayDeque<BluetoothGattCharacteristic> reads = new ArrayDeque<>();
    private final Runnable timeout = this::close;
    private BluetoothGatt gatt;

    private static UUID uuid(String id) {
        return UUID.fromString("0000" + id + "-0000-1000-8000-00805f9b34fb");
    }

    /** All calls and results are on the thread of the handler. */
    PenInformationReader(Handler handler, Listener listener) {
        this.handler = handler; this.listener = listener;
    }

    void start(Context context, BluetoothDevice device) {
        gatt = device.connectGatt(context, false, this, BluetoothDevice.TRANSPORT_LE);
        if (gatt != null) handler.postDelayed(timeout, TIMEOUT_MS);
    }

    void close() {
        handler.removeCallbacks(timeout);
        reads.clear();
        BluetoothGatt previous = gatt;
        gatt = null;
        if (previous == null) return;
        // This ends only this client. The session of the pen keeps the link.
        previous.disconnect();
        previous.close();
    }

    private void post(BluetoothGatt client, Runnable work) {
        handler.post(() -> {
            if (client != gatt) return;
            try {
                work.run();
            } catch (RuntimeException error) {
                Log.w(ShengStylusApplication.TAG, "Pen information unavailable", error);
                close();
            }
        });
    }

    @Override public void onConnectionStateChange(BluetoothGatt client, int status, int state) {
        post(client, () -> {
            if (status != BluetoothGatt.GATT_SUCCESS || state != BluetoothProfile.STATE_CONNECTED
                    || !client.discoverServices()) close();
        });
    }

    @Override public void onServicesDiscovered(BluetoothGatt client, int status) {
        post(client, () -> {
            add(client, BATTERY_SERVICE, BATTERY_LEVEL);
            add(client, DEVICE_INFORMATION, FIRMWARE_REVISION);
            next();
        });
    }

    @Override public void onCharacteristicRead(BluetoothGatt client,
            BluetoothGattCharacteristic characteristic, byte[] value, int status) {
        byte[] copy = value == null ? null : value.clone();
        post(client, () -> {
            if (reads.peek() != characteristic) return;
            reads.remove();
            if (status == BluetoothGatt.GATT_SUCCESS) {
                if (characteristic.getUuid().equals(BATTERY_LEVEL))
                    listener.onBattery(PenInformation.battery(copy));
                else listener.onFirmware(PenInformation.revision(copy));
            }
            next();
        });
    }

    private void add(BluetoothGatt client, UUID service, UUID characteristic) {
        BluetoothGattService found = client.getService(service);
        BluetoothGattCharacteristic item = found == null ? null : found.getCharacteristic(characteristic);
        if (item != null) reads.add(item);
    }

    private void next() {
        while (!reads.isEmpty()) {
            if (gatt.readCharacteristic(reads.peek())) return;
            reads.remove();
        }
        close();
    }
}
