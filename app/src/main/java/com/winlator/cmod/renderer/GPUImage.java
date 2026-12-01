package com.winlator.cmod.renderer;

import androidx.annotation.Keep;
import java.nio.ByteBuffer;

/** CPU-mappable AHardwareBuffer shared with the native EGL renderer (DRI3 client buffers). */
public class GPUImage {
    public long hardwareBufferPtr;
    public int format = 5;
    private ByteBuffer virtualData;
    public short stride;
    public int bufferWidth;
    public int bufferHeight;

    static {
        System.loadLibrary("winlator");
    }

    public GPUImage(short width, short height) {
        hardwareBufferPtr = createHardwareBuffer(width, height);
        if (hardwareBufferPtr != 0) {
            virtualData = lockHardwareBuffer(hardwareBufferPtr);
            if (virtualData == null) {
                System.err.println("Error: Failed to lock hardware buffer");
                destroyHardwareBuffer(hardwareBufferPtr);
                hardwareBufferPtr = 0;
            }
        } else {
            System.err.println("Error: Failed to create hardware buffer");
        }
    }

    public GPUImage(int socketFd) {
        hardwareBufferPtr = hardwareBufferFromSocket(socketFd);
        if (hardwareBufferPtr != 0) {
            virtualData = lockHardwareBuffer(hardwareBufferPtr);
            if (virtualData == null) {
                System.err.println("Error: Failed to lock hardware buffer");
                destroyHardwareBuffer(hardwareBufferPtr);
                hardwareBufferPtr = 0;
            }
        } else {
            System.err.println("Error: Failed to create hardware buffer");
        }
    }

    public short getStride() {
        return stride;
    }

    @Keep
    private void setBufferInfo(short stride, int format, int width, int height) {
        this.stride = stride;
        this.format = format;
        this.bufferWidth = width;
        this.bufferHeight = height;
    }

    public ByteBuffer getVirtualData() {
        return virtualData;
    }

    /** Unlocks the CPU mapping and releases this AHardwareBuffer reference. */
    public void destroy() {
        if (hardwareBufferPtr != 0) {
            if (virtualData != null) unlockHardwareBuffer(hardwareBufferPtr);
            virtualData = null;
            destroyHardwareBuffer(hardwareBufferPtr);
            hardwareBufferPtr = 0;
        }
    }

    private native long hardwareBufferFromSocket(int fd);

    private native long createHardwareBuffer(short width, short height);

    private native void destroyHardwareBuffer(long hardwareBufferPtr);

    private native void unlockHardwareBuffer(long hardwareBufferPtr);

    private native ByteBuffer lockHardwareBuffer(long hardwareBufferPtr);
}
