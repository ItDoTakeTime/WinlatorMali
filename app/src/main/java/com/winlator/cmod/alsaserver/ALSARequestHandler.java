package com.winlator.cmod.alsaserver;

import com.winlator.cmod.sysvshm.SysVSharedMemory;
import com.winlator.cmod.xconnector.Client;
import com.winlator.cmod.xconnector.RequestHandler;
import com.winlator.cmod.xconnector.XConnectorEpoll;
import com.winlator.cmod.xconnector.XInputStream;
import com.winlator.cmod.xconnector.XOutputStream;
import com.winlator.cmod.xconnector.XStreamLock;

import java.io.IOException;
import java.nio.ByteBuffer;

public class ALSARequestHandler implements RequestHandler {
    private int maxSHMemoryId = 0;

    @Override
    public boolean handleRequest(Client client) throws IOException {
        ALSAClient alsaClient = (ALSAClient)client.getTag();
        XInputStream inputStream = client.getInputStream();
        XOutputStream outputStream = client.getOutputStream();

        if (inputStream.available() < 5) return false;
        int requestStart = inputStream.getActivePosition();
        byte requestCode = inputStream.readByte();
        int requestLength = inputStream.readInt();
        if (requestLength < 0) throw new IOException("Negative ALSA request length");

        switch (requestCode) {
            case RequestCodes.CLOSE:
                requireEmptyPayload(requestLength, "CLOSE");
                alsaClient.release();
                break;
            case RequestCodes.START:
                requireEmptyPayload(requestLength, "START");
                alsaClient.start();
                break;
            case RequestCodes.STOP:
                requireEmptyPayload(requestLength, "STOP");
                alsaClient.stop();
                break;
            case RequestCodes.PAUSE:
                if (requestLength != 1) throw new IOException("Invalid ALSA PAUSE length");
                if (inputStream.available() < 1) {
                    inputStream.setActivePosition(requestStart);
                    return false;
                }
                int pauseEnabled = inputStream.readUnsignedByte();
                if (pauseEnabled > 1) throw new IOException("Invalid ALSA PAUSE value");
                if (pauseEnabled != 0) alsaClient.pause();
                else alsaClient.start();
                break;
            case RequestCodes.PREPARE:
                if (requestLength != 11) throw new IOException("Invalid ALSA PREPARE length");
                if (inputStream.available() < requestLength) {
                    inputStream.setActivePosition(requestStart);
                    return false;
                }

                byte channels = inputStream.readByte();
                int dataType = inputStream.readUnsignedByte();
                if (channels < 1 || channels > 2 ||
                        (dataType != ALSAClient.DataType.S16LE.ordinal() &&
                         dataType != ALSAClient.DataType.FLOATLE.ordinal())) {
                    throw new IOException("Unsupported ALSA PCM format");
                }
                alsaClient.setChannelCount(channels);
                alsaClient.setDataType(ALSAClient.DataType.values()[dataType]);
                alsaClient.setSampleRate(inputStream.readInt());
                alsaClient.setBufferSize(inputStream.readInt());
                int sharedMemoryFlag = inputStream.readUnsignedByte();
                if (sharedMemoryFlag > 1) throw new IOException("Invalid ALSA PREPARE shared-memory flag");
                boolean requestSharedMemory = sharedMemoryFlag != 0;
                boolean prepared = alsaClient.prepare();

                createSharedMemory(alsaClient, outputStream, requestSharedMemory && prepared, prepared);
                break;
            case RequestCodes.WRITE:
                if (requestLength == 0) break;
                int frameBytes = alsaClient.getChannelCount() * alsaClient.getDataType().byteCount;
                if (frameBytes <= 0 || requestLength % frameBytes != 0 ||
                        requestLength > alsaClient.getBufferSizeInBytes()) {
                    throw new IOException("Invalid ALSA PCM write size");
                }
                ByteBuffer buffer = alsaClient.getSharedBuffer();
                if (buffer != null) {
                    if (requestLength > buffer.capacity()) throw new IOException("ALSA shared write exceeds buffer");
                    buffer.clear();
                    buffer.limit(requestLength);
                    alsaClient.writeDataToStream(buffer);
                }
                else {
                    if (inputStream.available() < requestLength) {
                        inputStream.setActivePosition(requestStart);
                        return false;
                    }
                    alsaClient.writeDataToStream(inputStream.readByteBuffer(requestLength));
                }
                break;
            case RequestCodes.DRAIN:
                requireEmptyPayload(requestLength, "DRAIN");
                alsaClient.drain();
                break;
            case RequestCodes.POINTER:
                requireEmptyPayload(requestLength, "POINTER");
                try (XStreamLock lock = outputStream.lock()) {
                    outputStream.writeInt(alsaClient.pointer());
                }
                break;
            default:
                throw new IOException("Unknown ALSA request code: " + (requestCode & 0xff));
        }
        return true;
    }

    private static void requireEmptyPayload(int requestLength, String requestName) throws IOException {
        if (requestLength != 0) throw new IOException("Invalid ALSA " + requestName + " length");
    }

    private void createSharedMemory(ALSAClient alsaClient, XOutputStream outputStream,
                                    boolean requested, boolean prepared) throws IOException {
        int size = requested ? alsaClient.getBufferSizeInBytes() : 0;
        int fd = -1;
        boolean sharedMemoryReady = false;

        if (size > 0) {
            fd = SysVSharedMemory.createMemoryFd("alsa-shm" + (++maxSHMemoryId), size);
            if (fd >= 0) {
                ByteBuffer buffer = SysVSharedMemory.mapSHMSegment(fd, size, 0, false);
                if (buffer != null) {
                    alsaClient.setSharedBuffer(buffer);
                    sharedMemoryReady = true;
                }
                else {
                    XConnectorEpoll.closeFd(fd);
                    fd = -1;
                }
            }
        }

        try (XStreamLock lock = outputStream.lock()) {
            outputStream.writeByte((byte)(prepared ? 0 : 1));
            if (prepared && sharedMemoryReady) outputStream.setAncillaryFd(fd);
        }
        finally {
            if (fd >= 0) XConnectorEpoll.closeFd(fd);
        }
    }
}
