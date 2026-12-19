package com.astrous.phone;

import android.annotation.SuppressLint;
import android.bluetooth.*;
import android.bluetooth.le.*;
import android.content.Context;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelUuid;
import android.os.SystemClock;
import android.location.LocationManager;
import android.provider.Settings;

import java.nio.charset.StandardCharsets;
import java.io.ByteArrayOutputStream;
import java.util.UUID;
import java.util.function.Consumer;


@SuppressLint("MissingPermission")
final class WatchLink {
    private static final UUID SVC = UUID.fromString("0000ffe0-0000-1000-8000-00805f9b34fb");
    private static final UUID RX  = UUID.fromString("0000ffe1-0000-1000-8000-00805f9b34fb");
    private static final UUID TX  = UUID.fromString("0000ffe2-0000-1000-8000-00805f9b34fb");
    private static final UUID CCCD = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb");

    private final Handler main = new Handler(Looper.getMainLooper());
    private final Context context;
    private final Runnable changed;
    private final Consumer<String> received;
    private BluetoothLeScanner scanner;
    private ScanCallback scan;
    private BluetoothDevice target;
    private BluetoothGatt gatt;
    private BluetoothGattCharacteristic rx;
    private final ByteArrayOutputStream incoming = new ByteArrayOutputStream();
    private final RelayText pending = new RelayText();
    private int payload = 20, retries, reconnects;
    private boolean retrying, discovering;
    private final BondFlow pairing=new BondFlow();
    private final Runnable timeout = () -> {
        if (scanning()) disconnect("未找到手表");
        else if (pairing.pending()) pairingFailed("配对超时，请重新扫描");
        else lost("连接超时");
    };
    private final Runnable bonding = this::checkBond;
    private final Runnable discover = this::discoverServices;
    private final Runnable writeTimeout = () -> lost("发送超时");
    private final Runnable next = this::writeNext;
    private String state = "未连接";

    WatchLink(Context context, Runnable changed, Consumer<String> received) {
        this.context = context;
        this.changed = changed;
        this.received = received;
    }

    String address() { return target == null ? "" : target.getAddress(); }
    void restore(String address) {
        if (active()) return;
        try {
            BluetoothManager manager = context.getSystemService(BluetoothManager.class);
            if (manager == null || manager.getAdapter() == null || !BluetoothAdapter.checkBluetoothAddress(address)) return;
            target = manager.getAdapter().getRemoteDevice(address);
            start(true);
        } catch (SecurityException | IllegalStateException ex) { disconnect("请检查蓝牙权限"); }
    }
    boolean scanning() { return scan != null; }
    boolean linked() { return rx != null; }
    boolean active() { return scanning() || retrying || gatt != null; }
    boolean needsScan() { return pairing.needsScan(); }
    String state() { return state; }

    private void update(String state) {
        this.state = state;
        changed.run();
    }

    void disconnect(String reason) {
        main.removeCallbacksAndMessages(null);
        if (scan != null) {
            try { scanner.stopScan(scan); } catch (SecurityException | IllegalStateException ignored) {}
            scan = null;
        }
        if (gatt != null) {
            try { gatt.disconnect(); } catch (SecurityException | IllegalStateException ignored) {}
            try { gatt.close(); } catch (SecurityException ignored) {}
            gatt = null;
        }
        rx = null;
        discovering = retrying = false;
        payload = 20;
        retries = 0;
        incoming.reset();
        pending.clear();
        update(reason);
    }

    private void pairingFailed(String message) {
        pairing.failed();
        disconnect(message);
    }

    private void lost(String reason) {
        if (pairing.pending()) {
            
            
            try {
                if (target.getBondState()!=BluetoothDevice.BOND_BONDED) {
                    pairingFailed("配对未完成，请重新扫描");
                    return;
                }
            } catch (SecurityException e) { disconnect("请检查蓝牙权限"); return; }
        }
        if (target == null || reconnects >= 2) { disconnect(reason); return; }
        disconnect(reason);
        retrying = true;
        update("正在重连…");
        main.postDelayed(() -> {
            retrying = false;
            connect();
        }, ++reconnects * 1200L);
    }

    void start(boolean reconnect) {
        reconnects = 0;
        pairing.start(!reconnect);
        disconnect("未连接");
        try {
            BluetoothManager manager = context.getSystemService(BluetoothManager.class);
            BluetoothAdapter adapter = manager == null ? null : manager.getAdapter();
            if (adapter == null || !adapter.isEnabled()) {
                update("请开启蓝牙");
                return;
            }
            if (reconnect && target != null) {
                connect();
                return;
            }
            if (Build.VERSION.SDK_INT < 31) {
                LocationManager location = context.getSystemService(LocationManager.class);
                boolean enabled = Build.VERSION.SDK_INT >= 28
                        ? location != null && location.isLocationEnabled()
                        : Settings.Secure.getInt(context.getContentResolver(), Settings.Secure.LOCATION_MODE, 0) != 0;
                if (!enabled) {
                    update("请打开系统定位后扫描");
                    return;
                }
            }
            scanner = adapter.getBluetoothLeScanner();
            if (scanner == null) {
                update("蓝牙不可用");
                return;
            }
            scan = new ScanCallback() {
                @Override public void onScanResult(int type, ScanResult result) {
                    if (scan != this) return;
                    ScanRecord record = result.getScanRecord();
                    if (record == null) return;
                    
                    
                    byte[] marker = record.getServiceData(new ParcelUuid(SVC));
                    boolean w1 = marker != null && marker.length == 2 && marker[0] == 'W' && marker[1] == '1';
                    if (!w1 && !"Astrous Phone".equals(record.getDeviceName())) return;
                    target = result.getDevice();
                    disconnect("已发现手表");
                    connect();
                }
                @Override public void onScanFailed(int error) {
                    if (scan != this) return;
                    disconnect(error == 6 ? "扫描过于频繁，请稍后重试" : "扫描失败 (" + error + ")");
                }
            };
            ScanSettings settings = new ScanSettings.Builder()
                    .setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build();
            scanner.startScan(null, settings, scan);
            update("扫描中…");
            main.postDelayed(timeout, 20000);
        } catch (SecurityException | IllegalStateException e) {
            disconnect("请检查蓝牙权限");
        }
    }

    private void connect() {
        try {
            if (!pairing.canConnect(target.getBondState())) {
                pairingFailed("配对信息已失效，请重新扫描");
                return;
            }
            gatt = target.connectGatt(context, false, callbacks, BluetoothDevice.TRANSPORT_LE,
                    BluetoothDevice.PHY_LE_1M_MASK, main);
            if (gatt == null) { disconnect("连接失败"); return; }
            update("连接中…");
            main.postDelayed(timeout, 45000);
        } catch (SecurityException | IllegalStateException e) { disconnect("请检查蓝牙权限"); }
    }

    private void checkBond() {
        if (gatt == null) return;
        try {
            BondFlow.Step step=pairing.poll(target.getBondState(),SystemClock.elapsedRealtime());
            if (step==BondFlow.Step.WAIT) {
                main.postDelayed(bonding, 350);
                return;
            }
            if (step!=BondFlow.Step.READY) { pairingFailed("配对未完成，请重新扫描"); return; }
            main.removeCallbacks(timeout);
            main.postDelayed(timeout,20000);
            update("正在同步…");
            if (gatt.requestMtu(247)) main.postDelayed(discover, 1800);
            else discoverServices();
        } catch (SecurityException | IllegalStateException ex) { disconnect("蓝牙不可用"); }
    }

    private void discoverServices() {
        if (gatt == null || discovering) return;
        discovering = true;
        main.removeCallbacks(discover);
        try {
            if (!gatt.discoverServices()) lost("服务发现失败");
        } catch (SecurityException | IllegalStateException ex) { disconnect("蓝牙不可用"); }
    }

    private final BluetoothGattCallback callbacks = new BluetoothGattCallback() {
        @Override public void onConnectionStateChange(BluetoothGatt g, int status, int newState) {
            if (g != gatt) return;
            if (status != BluetoothGatt.GATT_SUCCESS || newState == BluetoothGatt.STATE_DISCONNECTED) {
                lost("已断开 ("+status+")");
            } else if (newState == BluetoothGatt.STATE_CONNECTED) {
                try {
                    BondFlow.Step step=pairing.connected(target.getBondState(),SystemClock.elapsedRealtime());
                    if (step!=BondFlow.Step.READY) {
                        if (step==BondFlow.Step.NEED_SCAN || (step==BondFlow.Step.CREATE && !target.createBond())) {
                            pairingFailed("无法发起配对，请重新扫描");
                            return;
                        }
                        update("请确认配对码");
                        main.removeCallbacks(timeout);
                        main.postDelayed(timeout,60000);
                    } else {
                        update("正在恢复连接…");
                    }
                    main.postDelayed(bonding, 350);
                } catch (SecurityException | IllegalStateException ex) { disconnect("蓝牙不可用"); }
            }
        }

        @Override public void onMtuChanged(BluetoothGatt g, int mtu, int status) {
            if (g != gatt) return;
            if (status == BluetoothGatt.GATT_SUCCESS && mtu >= 23) payload = Math.min(mtu - 3, 244);
            if ("正在同步…".equals(state)) discoverServices();
        }

        @Override public void onServicesDiscovered(BluetoothGatt g, int status) {
            if (g != gatt) return;
            try { subscribe(g, status); }
            catch (SecurityException | IllegalStateException ex) { disconnect("蓝牙不可用"); }
        }

        private void subscribe(BluetoothGatt g, int status) {
            BluetoothGattService service = g.getService(SVC);
            BluetoothGattCharacteristic tx = service == null ? null : service.getCharacteristic(TX);
            BluetoothGattDescriptor cccd = tx == null ? null : tx.getDescriptor(CCCD);
            if (status != BluetoothGatt.GATT_SUCCESS || cccd == null || service.getCharacteristic(RX) == null
                    || !g.setCharacteristicNotification(tx, true)) {
                disconnect("未找到手表服务");
                return;
            }
            byte[] value = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE;
            boolean started;
            if (Build.VERSION.SDK_INT >= 33) started = g.writeDescriptor(cccd, value) == BluetoothStatusCodes.SUCCESS;
            else {
                cccd.setValue(value);
                started = g.writeDescriptor(cccd);
            }
            if (!started) disconnect("订阅失败");
        }

        @Override public void onDescriptorWrite(BluetoothGatt g, BluetoothGattDescriptor d, int status) {
            if (g != gatt) return;
            if (status != BluetoothGatt.GATT_SUCCESS) { disconnect("订阅失败"); return; }
            main.removeCallbacks(timeout);
            BluetoothGattService service = g.getService(SVC);
            rx = service == null ? null : service.getCharacteristic(RX);
            if (rx == null) { disconnect("手表服务已变更"); return; }
            rx.setWriteType(BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT);
            reconnects = 0;
            update("已连接");
        }

        @Override public void onCharacteristicChanged(BluetoothGatt g, BluetoothGattCharacteristic c) {
            onCharacteristicChanged(g, c, c.getValue());
        }

        @Override public void onCharacteristicChanged(BluetoothGatt g, BluetoothGattCharacteristic c, byte[] bytes) {
            if (g == gatt && TX.equals(c.getUuid()) && bytes != null) {
                
                for (byte value : bytes) {
                    if (value == '\n') {
                        String frame = new String(incoming.toByteArray(), StandardCharsets.UTF_8);
                        incoming.reset();
                        if (!frame.isEmpty()) received.accept(frame);
                    } else if (incoming.size() < 65536) incoming.write(value);
                    else { disconnect("手表数据过长"); return; }
                }
            }
        }

        @Override public void onCharacteristicWrite(BluetoothGatt g, BluetoothGattCharacteristic c, int status) {
            if (g != gatt || !RX.equals(c.getUuid()) || !pending.busy()) return;
            main.removeCallbacks(writeTimeout);
            if (status != BluetoothGatt.GATT_SUCCESS) { retryWrite(); return; }
            pending.acknowledge();
            retries = 0;
            writeNext();
        }
    };

    void forward(String text) {
        if (rx == null || text.isEmpty()) return;
        if (pending.size() + text.length() > 98304) { lost("传输超时"); return; }
        pending.append(text);
        pending.append("\n");
        if (!pending.busy() && retries == 0) writeNext();
    }

    private void retryWrite() {
        pending.retry();
        if (++retries > 3) { lost("写入失败"); return; }
        main.postDelayed(next, 100L * retries);
    }

    private void writeNext() {
        if (rx == null) return;
        byte[] bytes = pending.next(payload);
        if (bytes == null) return;
        try {
            boolean started;
            if (Build.VERSION.SDK_INT >= 33) {
                started = gatt.writeCharacteristic(rx, bytes, BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT)
                        == BluetoothStatusCodes.SUCCESS;
            } else {
                rx.setValue(bytes);
                started = gatt.writeCharacteristic(rx);
            }
            if (started) main.postDelayed(writeTimeout, 5000);
            else retryWrite();
        } catch (SecurityException | IllegalStateException ex) { disconnect("蓝牙不可用"); }
    }
}
