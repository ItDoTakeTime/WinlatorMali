package com.winlator.cmod.xconnector;

import androidx.annotation.Keep;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.util.ArrayDeque;

public class ClientSocket {
    public final int fd;
    private final ArrayDeque<Integer> ancillaryFds = new ArrayDeque<>();

    static {
        System.loadLibrary("winlator");
    }

    public ClientSocket(int fd) {
        this.fd = fd;
    }

    public boolean hasAncillaryFds() {
        return !ancillaryFds.isEmpty();
    }

    public int getAncillaryFd() {
        return hasAncillaryFds() ? ancillaryFds.poll() : -1;
    }

    @Keep
    public void addAncillaryFd(int ancillaryFd) {
        ancillaryFds.add(ancillaryFd);
    }

    public void closeAncillaryFds() {
        while (!ancillaryFds.isEmpty()) {
            int ancillaryFd = ancillaryFds.poll();
            if (ancillaryFd >= 0) XConnectorEpoll.closeFd(ancillaryFd);
        }
    }

    public int read(ByteBuffer data) throws IOException {
        if (!data.hasRemaining()) return 0;
        int position = data.position();
        int bytesRead = read(fd, data, position, data.remaining());
        if (bytesRead > 0) {
            data.position(position + bytesRead);
            return bytesRead;
        }
        else if (bytesRead == 0) {
            return -1;
        }
        else throw new IOException("Failed to read data.");
    }

    public void write(ByteBuffer data) throws IOException {
        while (data.hasRemaining()) {
            int position = data.position();
            int bytesWritten = write(fd, data, position, data.remaining());
            if (bytesWritten > 0) data.position(position + bytesWritten);
            else if (bytesWritten == 0) throw new IOException("Socket write made no progress.");
            else throw new IOException("Failed to write data.");
        }
    }

    public int recvAncillaryMsg(ByteBuffer data) throws IOException {
        if (!data.hasRemaining()) return 0;
        int position = data.position();
        int bytesRead = recvAncillaryMsg(fd, data, position, data.remaining());
        if (bytesRead > 0) {
            data.position(position + bytesRead);
            return bytesRead;
        }
        else if (bytesRead == 0) {
            return -1;
        }
        else throw new IOException("Failed to receive ancillary messages.");
    }

    public void sendAncillaryMsg(ByteBuffer data, int ancillaryFd) throws IOException {
        int position = data.position();
        int bytesSent = sendAncillaryMsg(fd, data, position, data.remaining(), ancillaryFd);
        if (bytesSent <= 0) throw new IOException("Failed to send ancillary messages.");
        data.position(position + bytesSent);
        write(data);
    }

    private native int read(int fd, ByteBuffer data, int offset, int length);

    private native int write(int fd, ByteBuffer data, int offset, int length);

    private native int recvAncillaryMsg(int clientFd, ByteBuffer data, int offset, int length);

    private native int sendAncillaryMsg(int clientFd, ByteBuffer data, int offset, int length, int ancillaryFd);
}
