package com.winlator.cmod.xserver.extensions;

import android.util.SparseBooleanArray;
import android.util.SparseArray;

import com.winlator.cmod.core.Callback;

import com.winlator.cmod.xconnector.XInputStream;
import com.winlator.cmod.xconnector.XOutputStream;
import com.winlator.cmod.xconnector.XStreamLock;
import com.winlator.cmod.xserver.XClient;
import com.winlator.cmod.xserver.Drawable;
import com.winlator.cmod.xserver.errors.BadDrawable;
import com.winlator.cmod.xserver.errors.BadFence;
import com.winlator.cmod.xserver.errors.BadIdChoice;
import com.winlator.cmod.xserver.errors.BadImplementation;
import com.winlator.cmod.xserver.errors.BadMatch;
import com.winlator.cmod.xserver.errors.BadValue;
import com.winlator.cmod.xserver.errors.XRequestError;

import java.io.IOException;

public class SyncExtension implements Extension {
    public static final byte MAJOR_OPCODE = -104;
    private final SparseBooleanArray fences = new SparseBooleanArray();
    private final SparseArray<XClient> fenceOwners = new SparseArray<>();
    private final SparseArray<Callback<XClient>> fenceCleanupListeners = new SparseArray<>();

    private static abstract class ClientOpcodes {
        private static final byte CREATE_FENCE = 14;
        private static final byte TRIGGER_FENCE = 15;
        private static final byte RESET_FENCE = 16;
        private static final byte DESTROY_FENCE = 17;
        private static final byte QUERY_FENCE = 18;
        private static final byte AWAIT_FENCE = 19;
    }

    @Override
    public String getName() {
        return "SYNC";
    }

    @Override
    public byte getMajorOpcode() {
        return MAJOR_OPCODE;
    }

    @Override
    public byte getFirstErrorId() {
        return Byte.MIN_VALUE;
    }

    @Override
    public byte getFirstEventId() {
        return 0;
    }

    public void setTriggered(int id) {
        synchronized (fences) {
            if (fences.indexOfKey(id) >= 0) {
                fences.put(id, true);
                fences.notifyAll();
            }
        }
    }

    private void createFence(XClient client, XInputStream inputStream, XOutputStream outputStream) throws IOException, XRequestError {
        synchronized (fences) {
            int drawableId = inputStream.readInt();
            int id = inputStream.readInt();

            Drawable drawable = client.xServer.drawableManager.getDrawable(drawableId);
            if (drawable == null) throw new BadDrawable(drawableId);
            if (!client.isValidResourceId(id) || fences.indexOfKey(id) >= 0) throw new BadIdChoice(id);

            boolean initiallyTriggered = inputStream.readByte() == 1;
            inputStream.skip(3);

            fences.put(id, initiallyTriggered);
            fenceOwners.put(id, client);
            final int fenceId = id;
            Callback<XClient> cleanup = destroyedClient -> {
                synchronized (fences) {
                    if (fenceOwners.get(fenceId) == destroyedClient) {
                        fenceOwners.remove(fenceId);
                        fenceCleanupListeners.remove(fenceId);
                        fences.delete(fenceId);
                        fences.notifyAll();
                    }
                }
            };
            fenceCleanupListeners.put(id, cleanup);
            client.addOnDestroyListener(cleanup);
        }
    }

    private void triggerFence(XClient client, XInputStream inputStream, XOutputStream outputStream) throws IOException, XRequestError {
        synchronized (fences) {
            int id = inputStream.readInt();
            if (fences.indexOfKey(id) < 0) throw new BadFence(id);
            fences.put(id, true);
            fences.notifyAll();
        }
    }

    private void resetFence(XClient client, XInputStream inputStream, XOutputStream outputStream) throws IOException, XRequestError {
        synchronized (fences) {
            int id = inputStream.readInt();
            if (fences.indexOfKey(id) < 0) throw new BadFence(id);

            boolean triggered = fences.get(id);
            if (!triggered) throw new BadMatch();

            fences.put(id, false);
        }
    }

    private void destroyFence(XClient client, XInputStream inputStream, XOutputStream outputStream) throws IOException, XRequestError {
        synchronized (fences) {
            int id = inputStream.readInt();
            if (fences.indexOfKey(id) < 0) throw new BadFence(id);
            XClient owner = fenceOwners.get(id);
            Callback<XClient> cleanup = fenceCleanupListeners.get(id);
            if (owner != null && cleanup != null) owner.removeOnDestroyListener(cleanup);
            fenceCleanupListeners.remove(id);
            fences.delete(id);
            fenceOwners.remove(id);
            fences.notifyAll();
        }
    }

    private void queryFence(XClient client, XInputStream inputStream, XOutputStream outputStream) throws IOException, XRequestError {
        int id = inputStream.readInt();
        synchronized (fences) {
            if (fences.indexOfKey(id) < 0) throw new BadFence(id);
            try (XStreamLock lock = outputStream.lock()) {
                outputStream.writeByte((byte)1);
                outputStream.writeByte((byte)0);
                outputStream.writeShort(client.getSequenceNumber());
                outputStream.writeInt(0);
                outputStream.writeByte((byte)(fences.get(id) ? 1 : 0));
                outputStream.writePad(23);
            }
        }
    }

    private void awaitFence(XClient client, XInputStream inputStream, XOutputStream outputStream) throws IOException, XRequestError {
        int length = client.getRemainingRequestLength();
        if (length == 0 || (length & 3) != 0) throw new BadValue(length);

        int[] ids = new int[length / 4];
        for (int i = 0; i < ids.length; i++) ids[i] = inputStream.readInt();

        boolean requestLockReleased = false;
        try {
            synchronized (fences) {
                for (int id : ids) {
                    if (fences.indexOfKey(id) < 0) throw new BadFence(id);
                }

                for (int id : ids) {
                    if (fences.get(id)) return;
                }

                /*
                 * X requests are normally serialized. Release that dispatch
                 * lock while waiting so another client can trigger or destroy
                 * a fence; keep the fence monitor until wait() atomically
                 * releases it to avoid losing a wakeup.
                 */
                client.xServer.unlockRequestProcessing();
                requestLockReleased = true;

                while (true) {
                    boolean anyTriggered = false;
                    boolean destroyed = false;
                    for (int id : ids) {
                        if (fences.indexOfKey(id) < 0) {
                            destroyed = true;
                            break;
                        }
                        if (fences.get(id)) {
                            anyTriggered = true;
                            break;
                        }
                    }
                    if (anyTriggered || destroyed) return;
                    fences.wait();
                }
            }
        }
        catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            throw new IOException("Interrupted while awaiting X Sync fence.", e);
        }
        finally {
            if (requestLockReleased) client.xServer.lockRequestProcessing();
        }
    }

    @Override
    public void handleRequest(XClient client, XInputStream inputStream, XOutputStream outputStream) throws IOException, XRequestError {
        int opcode = client.getRequestData();
        switch (opcode) {
            case ClientOpcodes.CREATE_FENCE :
                createFence(client, inputStream, outputStream);
                break;
            case ClientOpcodes.TRIGGER_FENCE:
                triggerFence(client, inputStream, outputStream);
                break;
            case ClientOpcodes.RESET_FENCE:
                resetFence(client, inputStream, outputStream);
                break;
            case ClientOpcodes.DESTROY_FENCE:
                destroyFence(client, inputStream, outputStream);
                break;
            case ClientOpcodes.QUERY_FENCE:
                queryFence(client, inputStream, outputStream);
                break;
            case ClientOpcodes.AWAIT_FENCE:
                awaitFence(client, inputStream, outputStream);
                break;
            default:
                throw new BadImplementation();
        }
    }
}
