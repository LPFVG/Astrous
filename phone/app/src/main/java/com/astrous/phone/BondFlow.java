package com.astrous.phone;

import static android.bluetooth.BluetoothDevice.*;


final class BondFlow {
    enum Step { CREATE, WAIT, READY, NEED_SCAN }
    private boolean interactive, pending, needsScan;
    private long graceUntil;

    void start(boolean fromScan) {
        interactive=fromScan;
        pending=needsScan=false;
        graceUntil=0;
    }
    boolean canConnect(int state) {
        return interactive || state==BOND_BONDED || state==BOND_BONDING;
    }
    boolean pending() { return pending; }
    boolean needsScan() { return needsScan; }
    void failed() { needsScan=true; pending=interactive=false; }

    Step connected(int state,long now) {
        boolean request=interactive;
        interactive=false;
        if (state==BOND_BONDED) {
            pending=false;
            return Step.READY;
        }
        if (state!=BOND_BONDING && !request) return Step.NEED_SCAN;
        pending=true;
        
        
        graceUntil=state==BOND_BONDING ? 0 : now+2500;
        return state==BOND_BONDING ? Step.WAIT : Step.CREATE;
    }
    Step poll(int state,long now) {
        if (state==BOND_BONDED) {
            pending=false;
            return Step.READY;
        }
        if (state==BOND_BONDING) {
            graceUntil=0;
            return Step.WAIT;
        }
        return pending && now<graceUntil ? Step.WAIT : Step.NEED_SCAN;
    }
}
