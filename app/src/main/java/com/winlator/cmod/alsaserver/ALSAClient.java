package com.winlator.cmod.alsaserver;

import com.winlator.cmod.sysvshm.SysVSharedMemory;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

public class ALSAClient {
    public enum DataType {
        U8(1), S16LE(2), S16BE(2), FLOATLE(4), FLOATBE(4);
        public final byte byteCount;

        DataType(int byteCount) {
            this.byteCount = (byte)byteCount;
        }
    }
    private DataType dataType = DataType.U8;
    private byte channelCount = 2;
    private int sampleRate = 0;
    private int position;
    private int bufferSize;
    private int frameBytes;
    private ByteBuffer sharedBuffer;
    private boolean playing = false;
    private boolean configurationValid = false;
    private long streamPtr = 0;

    static {
        System.loadLibrary("winlator");
    }

    public void release() {
        if (sharedBuffer != null) {
            SysVSharedMemory.unmapSHMSegment(sharedBuffer, sharedBuffer.capacity());
            sharedBuffer = null;
        }

        if (playing && streamPtr > 0) stop(streamPtr);
        if (streamPtr > 0) close(streamPtr);
        playing = false;
        streamPtr = 0;
    }

    public boolean prepare() {
        position = 0;
        configurationValid = false;
        release();

        if (dataType == null || channelCount < 1 || channelCount > 2 ||
                sampleRate < 8000 || sampleRate > 48000 || bufferSize <= 0) {
            frameBytes = 0;
            return false;
        }

        frameBytes = channelCount * dataType.byteCount;
        if (frameBytes <= 0 || (long)bufferSize * frameBytes > Integer.MAX_VALUE) {
            frameBytes = 0;
            return false;
        }

        configurationValid = true;
        streamPtr = create(dataType.ordinal(), channelCount, sampleRate, bufferSize);
        if (streamPtr <= 0) return false;

        if (start(streamPtr) != 0) {
            close(streamPtr);
            streamPtr = 0;
            return false;
        }

        playing = true;
        return true;
    }

    public void start() {
        if (playing) return;

        if (streamPtr <= 0) {
            recreateStream();
            return;
        }

        if (isDisconnected(streamPtr)) {
            recreateStream();
            return;
        }

        if (start(streamPtr) == 0) {
            playing = true;
        }
        else if (isDisconnected(streamPtr)) {
            recreateStream();
        }
    }

    public void stop() {
        if (streamPtr > 0 && playing) {
            if (stop(streamPtr) == 0) playing = false;
        }
    }

    public void pause() {
        if (streamPtr > 0 && playing) {
            if (pause(streamPtr) == 0) playing = false;
        }
    }

    public void drain() {
        if (streamPtr > 0 && playing && stop(streamPtr) == 0) playing = false;
    }

    private boolean recreateStream() {
        if (!configurationValid || dataType == null || channelCount < 1 || channelCount > 2 ||
                sampleRate < 8000 || sampleRate > 48000 || bufferSize <= 0 ||
                frameBytes != channelCount * dataType.byteCount ||
                (long)bufferSize * frameBytes > Integer.MAX_VALUE) {
            return false;
        }

        long oldStream = streamPtr;
        streamPtr = 0;
        playing = false;

        if (oldStream > 0) close(oldStream);

        long replacement = create(dataType.ordinal(), channelCount, sampleRate, bufferSize);
        if (replacement <= 0) return false;

        if (start(replacement) != 0) {
            close(replacement);
            return false;
        }

        streamPtr = replacement;
        playing = true;
        return true;
    }

    public void writeDataToStream(ByteBuffer data) {
        if (data == null || !playing || streamPtr <= 0 || frameBytes <= 0 || bufferSize <= 0) return;

        if (dataType == DataType.S16LE || dataType == DataType.FLOATLE) {
            data.order(ByteOrder.LITTLE_ENDIAN);
        }
        else if (dataType == DataType.S16BE || dataType == DataType.FLOATBE) {
            data.order(ByteOrder.BIG_ENDIAN);
        }

        int initialPosition = data.position();
        int initialLimit = data.limit();
        int byteCount = data.remaining();
        if (byteCount == 0 || byteCount % frameBytes != 0) return;

        int remainingFrames = byteCount / frameBytes;
        boolean recoveryAttempted = false;
        while (remainingFrames > 0 && playing) {
            int framesWritten = write(streamPtr, data, remainingFrames);
            if (framesWritten < 0 && !recoveryAttempted && isDisconnected(streamPtr)) {
                recoveryAttempted = true;
                if (recreateStream()) continue;
                playing = false;
                break;
            }
            if (framesWritten <= 0 || framesWritten > remainingFrames) {
                if (framesWritten < 0 && isDisconnected(streamPtr)) playing = false;
                break;
            }

            int bytesWritten = framesWritten * frameBytes;
            data.position(data.position() + bytesWritten);
            remainingFrames -= framesWritten;
            position = (int)(((long)position + framesWritten) % bufferSize);
        }

        data.limit(initialLimit);
        data.position(initialPosition);
    }

    public int pointer() {
        return position;
    }

    public void setDataType(DataType dataType) {
        this.dataType = dataType;
    }

    public void setChannelCount(int channelCount) {
        this.channelCount = (byte)channelCount;
    }

    public void setSampleRate(int sampleRate) {
        this.sampleRate = sampleRate;
    }

    public void setBufferSize(int bufferSize) {
        this.bufferSize = bufferSize;
    }

    public ByteBuffer getSharedBuffer() {
        return sharedBuffer;
    }

    public void setSharedBuffer(ByteBuffer sharedBuffer) {
        this.sharedBuffer = sharedBuffer;
    }

    public DataType getDataType() {
        return dataType;
    }

    public byte getChannelCount() {
        return channelCount;
    }

    public int getSampleRate() {
        return sampleRate;
    }

    public int getBufferSize() {
        return bufferSize;
    }

    public int getBufferSizeInBytes() {
        if (frameBytes <= 0 || bufferSize <= 0) return 0;
        long size = (long)bufferSize * frameBytes;
        return size <= Integer.MAX_VALUE ? (int)size : 0;
    }

    public int computeLatencyMillis() {
        if (sampleRate <= 0 || bufferSize <= 0) return 0;
        return (int)(((long)bufferSize * 1000L) / sampleRate);
    }

    private native long create(int format, byte channelCount, int sampleRate, int bufferSize);

    private native int write(long streamPtr, ByteBuffer buffer, int numFrames);

    private native boolean isDisconnected(long streamPtr);

    private native int start(long streamPtr);

    private native int stop(long streamPtr);

    private native int pause(long streamPtr);

    private native int flush(long streamPtr);

    private native void close(long streamPtr);
}
