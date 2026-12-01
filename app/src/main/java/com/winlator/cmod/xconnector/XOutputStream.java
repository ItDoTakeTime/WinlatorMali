package com.winlator.cmod.xconnector;

import com.winlator.cmod.xserver.XServer;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.concurrent.locks.ReentrantLock;

public class XOutputStream {
    private static final byte[] ZERO = new byte[64];
    public ByteBuffer buffer;
    public final ClientSocket clientSocket;
    private final ReentrantLock lock = new ReentrantLock();
    private int ancillaryFd = -1;

    public XOutputStream(int initialCapacity) {
        this(null, initialCapacity);
    }

    public XOutputStream(ClientSocket clientSocket, int initialCapacity) {
        if (initialCapacity <= 0) throw new IllegalArgumentException("Initial output capacity must be positive.");
        this.clientSocket = clientSocket;
        buffer = ByteBuffer.allocateDirect(initialCapacity);
    }

    public void setByteOrder(ByteOrder byteOrder) {
        buffer.order(byteOrder);
    }

    public void setAncillaryFd(int ancillaryFd) {
        lock.lock();
        try {
            if (this.ancillaryFd != -1 && this.ancillaryFd != ancillaryFd) {
                XConnectorEpoll.closeFd(this.ancillaryFd);
            }
            this.ancillaryFd = ancillaryFd;
        }
        finally {
            lock.unlock();
        }
    }

    public void writeByte(byte value) {
        ensureSpaceIsAvailable(1);
        buffer.put(value);
    }

    public void writeShort(short value) {
        ensureSpaceIsAvailable(2);
        buffer.putShort(value);
    }

    public void writeInt(int value) {
        ensureSpaceIsAvailable(4);
        buffer.putInt(value);
    }

    public void writeLong(long value) {
        ensureSpaceIsAvailable(8);
        buffer.putLong(value);
    }

    public void writeString8(String str) {
        byte[] bytes = str.getBytes(XServer.LATIN1_CHARSET);
        int length = -str.length() & 3;
        ensureSpaceIsAvailable(bytes.length + length);
        buffer.put(bytes);
        if (length > 0) writePad(length);
    }

    public void write(byte[] data) {
        write(data, 0, data.length);
    }

    public void write(byte[] data, int offset, int length) {
        ensureSpaceIsAvailable(length);
        buffer.put(data, offset, length);
    }

    public void write(ByteBuffer data) {
        ensureSpaceIsAvailable(data.remaining());
        buffer.put(data);
    }

    public void writePad(int length) {
        if (length < 0) throw new IllegalArgumentException("Padding length cannot be negative.");
        while (length > 0) {
            int chunkLength = Math.min(length, ZERO.length);
            write(ZERO, 0, chunkLength);
            length -= chunkLength;
        }
    }

    private void flush() throws IOException {
        if (buffer.position() != 0) {
            buffer.flip();

            int fdToSend = ancillaryFd;
            if (fdToSend != -1) ancillaryFd = -1;

            try {
                if (fdToSend != -1) clientSocket.sendAncillaryMsg(buffer, fdToSend);
                else clientSocket.write(buffer);

                buffer.clear();
            }
            catch (IOException e) {
                if (fdToSend != -1 && buffer.position() == 0) ancillaryFd = fdToSend;
                buffer.compact();
                throw e;
            }
        }
    }

    public XStreamLock lock() {
        return new OutputStreamLock();
    }

    private void ensureSpaceIsAvailable(int length) {
        if (length < 0) throw new IllegalArgumentException("Output length cannot be negative.");
        int position = buffer.position();
        if (length <= buffer.capacity() - position) return;
        if (length > Integer.MAX_VALUE - position) throw new IllegalArgumentException("XConnector output buffer is too large.");

        int requiredCapacity = position + length;
        ByteBuffer newBuffer = ByteBuffer.allocateDirect(requiredCapacity).order(buffer.order());
        buffer.flip();
        newBuffer.put(buffer);
        buffer = newBuffer;
    }

    private class OutputStreamLock implements XStreamLock {
        public OutputStreamLock() {
            lock.lock();
        }

        @Override
        public void close() throws IOException {
            try {
                flush();
            }
            finally {
                lock.unlock();
            }
        }
    }

    public void writeSuccessReply(int sequenceNumber, int replyLength) throws IOException {
        try (XStreamLock lock = lock()) {
            writeByte((byte) 1);       // Response Code for Success
            writeByte((byte) 0);       // Unused
            writeShort((short) sequenceNumber);  // Sequence number
            writeInt(replyLength);     // Reply length in 4-byte units
            writePad(24);              // Unused padding
        }
    }

}