package com.winlator.cmod.xserver;

import android.util.SparseArray;

import com.winlator.cmod.sysvshm.SysVSharedMemory;

import java.nio.ByteBuffer;

public class SHMSegmentManager {
    private final SysVSharedMemory sysVSharedMemory;
    private final SparseArray<ByteBuffer> shmSegments = new SparseArray<>();

    public SHMSegmentManager(SysVSharedMemory sysVSharedMemory) {
        this.sysVSharedMemory = sysVSharedMemory;
    }

    public void attach(int xid, int shmid) {
        ByteBuffer currentData = shmSegments.get(xid);
        ByteBuffer newData = sysVSharedMemory.attach(shmid);
        if (newData == null) return;
        if (currentData == newData) return;

        shmSegments.put(xid, newData);
        if (currentData != null) sysVSharedMemory.detach(currentData);
    }

    public void detach(int xid) {
        ByteBuffer data = shmSegments.get(xid);
        if (data != null) {
            sysVSharedMemory.detach(data);
            shmSegments.remove(xid);
        }
    }

    public ByteBuffer getData(int xid) {
        return shmSegments.get(xid);
    }
}