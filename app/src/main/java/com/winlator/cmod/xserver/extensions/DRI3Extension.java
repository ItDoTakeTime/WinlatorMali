package com.winlator.cmod.xserver.extensions;

import android.util.Log;
import android.util.SparseArray;
import com.winlator.cmod.renderer.GPUImage;

import static com.winlator.cmod.xserver.XClientRequestHandler.RESPONSE_CODE_SUCCESS;

import com.winlator.cmod.xconnector.XConnectorEpoll;
import com.winlator.cmod.xconnector.XInputStream;
import com.winlator.cmod.xconnector.XOutputStream;
import com.winlator.cmod.xconnector.XStreamLock;
import com.winlator.cmod.xserver.Drawable;
import com.winlator.cmod.xserver.Pixmap;
import com.winlator.cmod.xserver.Window;
import com.winlator.cmod.xserver.XClient;
import com.winlator.cmod.xserver.XLock;
import com.winlator.cmod.xserver.XResource;
import com.winlator.cmod.xserver.XResourceManager;
import com.winlator.cmod.xserver.XServer;
import com.winlator.cmod.xserver.errors.BadDrawable;
import com.winlator.cmod.xserver.errors.BadIdChoice;
import com.winlator.cmod.xserver.errors.BadImplementation;
import com.winlator.cmod.xserver.errors.BadMatch;
import com.winlator.cmod.xserver.errors.BadWindow;
import com.winlator.cmod.xserver.errors.BadValue;
import com.winlator.cmod.xserver.errors.XRequestError;

import java.io.IOException;

public class DRI3Extension implements Extension, XResourceManager.OnResourceLifecycleListener {
    public static final byte MAJOR_OPCODE = -102;
    private XServer xServer;
    private final SparseArray<DirectContent> directContents = new SparseArray<DirectContent>();
    
    private class DirectContent {
        Window window;
        Pixmap content;
        
        private DirectContent(Window window, Pixmap pixmap) {
            this.window = window;
            this.content = pixmap;
        }
    }

    private static abstract class ClientOpcodes {
        private static final byte QUERY_VERSION = 0;
        private static final byte OPEN = 1;
        private static final byte FENCE_FROM_FD = 4;
        private static final byte PIXMAP_FROM_BUFFER = 2;
        private static final byte GET_SUPPORTED_MODIFIERS = 6;
        private static final byte PIXMAP_FROM_BUFFERS = 7;
    }
    
    public DRI3Extension() {}

    public DRI3Extension(XServer xserver) {
        this.xServer = xserver;
        if (xserver != null && xserver.pixmapManager != null) {
            this.xServer.pixmapManager.addOnResourceLifecycleListener(this);
        }
    }

    @Override
    public String getName() {
        return "DRI3";
    }

    @Override
    public byte getMajorOpcode() {
        return MAJOR_OPCODE;
    }

    @Override
    public byte getFirstErrorId() {
        return 0;
    }

    @Override
    public byte getFirstEventId() {
        return 0;
    }

    private void queryVersion(XClient client, XInputStream inputStream, XOutputStream outputStream) throws IOException, XRequestError {
        long requestedMajor = inputStream.readUnsignedInt();
        long requestedMinor = inputStream.readUnsignedInt();
        long supportedMajor = 1;
        long supportedMinor = 2;

        if (supportedMajor > requestedMajor ||
            (supportedMajor == requestedMajor && supportedMinor > requestedMinor)) {
            supportedMajor = requestedMajor;
            supportedMinor = requestedMinor;
        }

        try (XStreamLock lock = outputStream.lock()) {
            outputStream.writeByte(RESPONSE_CODE_SUCCESS);
            outputStream.writeByte((byte)0);
            outputStream.writeShort(client.getSequenceNumber());
            outputStream.writeInt(0);
            outputStream.writeInt((int)supportedMajor);
            outputStream.writeInt((int)supportedMinor);
            outputStream.writePad(16);
        }
    }

    private void open(XClient client, XInputStream inputStream, XOutputStream outputStream) throws IOException, XRequestError {
        int drawableId = inputStream.readInt();
        inputStream.skip(4);

        Drawable drawable = client.xServer.drawableManager.getDrawable(drawableId);
        if (drawable == null) throw new BadDrawable(drawableId);

        // Preserve the original Android compatibility response. This renderer
        // has no DRM render-node FD, but the 1.2 baseline acknowledged this
        // capability probe with nfd=0 instead of aborting the client's probe.
        try (XStreamLock lock = outputStream.lock()) {
            outputStream.writeByte(RESPONSE_CODE_SUCCESS);
            outputStream.writeByte((byte)0);
            outputStream.writeShort(client.getSequenceNumber());
            outputStream.writeInt(0);
            outputStream.writePad(24);
        }
    }

    private void fenceFromFd(XClient client, XInputStream inputStream) throws IOException, XRequestError {
        int drawableId = inputStream.readInt();
        inputStream.readInt(); // fence XID
        inputStream.readUnsignedByte(); // initially triggered
        inputStream.skip(3);

        int fd = inputStream.getAncillaryFd();
        if (fd >= 0) XConnectorEpoll.closeFd(fd);

        // The current SYNC implementation models software fences only; it cannot
        // import a sync_file FD without a native fence bridge.
        Drawable drawable = client.xServer.drawableManager.getDrawable(drawableId);
        if (drawable == null) throw new BadDrawable(drawableId);
        throw new BadImplementation();
    }

    private void getSupportedModifiers(XClient client, XInputStream inputStream, XOutputStream outputStream) throws IOException, XRequestError {
        int windowId = inputStream.readInt();
        inputStream.readUnsignedByte(); // depth
        inputStream.readUnsignedByte(); // bits per pixel
        inputStream.skip(2);

        Window window = client.xServer.windowManager.getWindow(windowId);
        if (window == null) throw new BadWindow(windowId);

        // No DRM modifier is advertised: Android AHardwareBuffer imports do not expose
        // a verified DRM modifier through this renderer. Empty lists force legacy sharing.
        try (XStreamLock lock = outputStream.lock()) {
            outputStream.writeByte(RESPONSE_CODE_SUCCESS);
            outputStream.writeByte((byte)0);
            outputStream.writeShort(client.getSequenceNumber());
            outputStream.writeInt(0);
            outputStream.writeInt(0);
            outputStream.writeInt(0);
            outputStream.writePad(16);
        }
    }

    private void pixmapFromBuffer(XClient client, XInputStream inputStream, XOutputStream outputStream) throws IOException, XRequestError {
        int pixmapId = inputStream.readInt();
        int windowId = inputStream.readInt();
        long size = inputStream.readUnsignedInt();
        int width = inputStream.readUnsignedShort();
        int height = inputStream.readUnsignedShort();
        int stride = inputStream.readUnsignedShort();
        int depth = inputStream.readUnsignedByte();
        int bitsPerPixel = inputStream.readUnsignedByte();

        int fd = inputStream.getAncillaryFd();
        boolean fdTransferred = false;
        try {
            Window window = client.xServer.windowManager.getWindow(windowId);
            if (window == null) throw new BadWindow(windowId);
            Pixmap pixmap = client.xServer.pixmapManager.getPixmap(pixmapId);
            if (pixmap != null) throw new BadIdChoice(pixmapId);
            if (fd < 0 || width <= 0 || height <= 0 || stride < (long)width * 4L ||
                size == 0 || size < (long)stride * height || bitsPerPixel != 32 ||
                (depth != 24 || client.xServer.pixmapManager.getVisualForDepth((byte)depth) == null)) {
                throw new BadValue(pixmapId);
            }
            fdTransferred = true;
            pixmapFromHardwareBuffer(client, pixmapId, width, height, (byte)depth, fd, window, stride);
        }
        finally {
            if (!fdTransferred && fd >= 0) XConnectorEpoll.closeFd(fd);
        }
    }

    private void pixmapFromBuffers(XClient client, XInputStream inputStream, XOutputStream outputStream) throws IOException, XRequestError {
        int pixmapId = inputStream.readInt();
        int windowId = inputStream.readInt();
        int bufferCount = inputStream.readUnsignedByte();
        inputStream.skip(3);
        int width = inputStream.readUnsignedShort();
        int height = inputStream.readUnsignedShort();
        long stride = inputStream.readUnsignedInt();
        long offset = inputStream.readUnsignedInt();
        inputStream.skip(24);
        int depth = inputStream.readUnsignedByte();
        int bitsPerPixel = inputStream.readUnsignedByte();
        inputStream.skip(2);
        long modifier = inputStream.readLong();

        int fd = -1;
        boolean ancillaryComplete = true;
        boolean hasSingleBuffer = bufferCount == 1;
        for (int i = 0; i < bufferCount; i++) {
            int receivedFd = inputStream.getAncillaryFd();
            if (receivedFd < 0) {
                ancillaryComplete = false;
            }
            else if (i == 0 && hasSingleBuffer) {
                fd = receivedFd;
            }
            else {
                XConnectorEpoll.closeFd(receivedFd);
            }
        }

        boolean fdTransferred = false;
        try {
            Window window = client.xServer.windowManager.getWindow(windowId);
            if (window == null) throw new BadWindow(windowId);
            Pixmap pixmap = client.xServer.pixmapManager.getPixmap(pixmapId);
            if (pixmap != null) throw new BadIdChoice(pixmapId);

            // This importer currently accepts one linear, 32-bpp AHardwareBuffer plane only.
            if (!hasSingleBuffer || !ancillaryComplete || fd < 0 || width <= 0 || height <= 0 ||
                width > Short.MAX_VALUE || height > Short.MAX_VALUE ||
                stride < (long)width * 4L || offset != 0 ||
                bitsPerPixel != 32 || modifier != 0 || depth != 24 ||
                client.xServer.pixmapManager.getVisualForDepth((byte)depth) == null) {
                throw new BadValue(pixmapId);
            }

            fdTransferred = true;
            pixmapFromHardwareBuffer(client, pixmapId, width, height, (byte)depth, fd, window, stride);
        }
        finally {
            if (!fdTransferred) XConnectorEpoll.closeFd(fd);
        }
    }
    
    private void pixmapFromHardwareBuffer(XClient client, int pixmapId, int width, int height, byte depth, int fd, Window window, long expectedStrideBytes) throws IOException, XRequestError {
        GPUImage gpuImage = null;
        Drawable drawable = null;
        boolean pixmapCreated = false;
        try {
            if (fd < 0 || width <= 0 || height <= 0 || width > Short.MAX_VALUE ||
                height > Short.MAX_VALUE || depth != 24 ||
                client.xServer.pixmapManager.getVisualForDepth(depth) == null) {
                throw new BadValue(pixmapId);
            }

            gpuImage = new GPUImage(fd);
            if (gpuImage.hardwareBufferPtr == 0 ||
                gpuImage.getStride() <= 0 || (long)gpuImage.getStride() * 4L != expectedStrideBytes ||
                gpuImage.bufferWidth < width || gpuImage.bufferHeight < height ||
                gpuImage.format != 5 ||
                (gpuImage.getVirtualData() != null && gpuImage.getVirtualData().capacity() < expectedStrideBytes * height)) {
                throw new BadImplementation();
            }

            drawable = client.xServer.drawableManager.createDrawableFromGPUImage(
                    pixmapId, (short)width, (short)height, depth, gpuImage);
            if (drawable == null) throw new BadIdChoice(pixmapId);

            // DrawableManager now owns the imported buffer; its removal path releases the mapping.
            gpuImage = null;
            final Drawable importedDrawable = drawable;
            drawable.setOnDrawListener(() ->
                    client.xServer.windowManager.triggerOnUpdateWindowContentDirect(window, importedDrawable));

            Pixmap pixmap = client.xServer.pixmapManager.createPixmap(drawable);
            if (pixmap == null) throw new BadIdChoice(pixmapId);
            pixmapCreated = true;
            client.registerAsOwnerOfResource(pixmap);

            DirectContent directContent = new DirectContent(window, pixmap);
            directContents.put(pixmap.id, directContent);
            if (client.xServer.getRenderer() != null) {
                client.xServer.getRenderer().addDirectContent(window, drawable);
            }
        }
        catch (XRequestError | RuntimeException | Error e) {
            if (pixmapCreated) client.xServer.pixmapManager.freePixmap(pixmapId);
            else if (drawable != null) client.xServer.drawableManager.removeDrawable(pixmapId);
            else if (gpuImage != null) gpuImage.destroy();
            throw e;
        }
        finally {
            XConnectorEpoll.closeFd(fd);
        }
    }

    @Override
    public void handleRequest(XClient client, XInputStream inputStream, XOutputStream outputStream) throws IOException, XRequestError {
        int opcode = client.getRequestData();
        switch (opcode) {
            case ClientOpcodes.QUERY_VERSION :
                queryVersion(client, inputStream, outputStream);
                break;
            case ClientOpcodes.OPEN :
                try (XLock lock = client.xServer.lock(XServer.Lockable.DRAWABLE_MANAGER)) {
                    open(client, inputStream, outputStream);
                }
                break;
            case ClientOpcodes.PIXMAP_FROM_BUFFER:
                try (XLock lock = client.xServer.lock(XServer.Lockable.WINDOW_MANAGER, XServer.Lockable.PIXMAP_MANAGER, XServer.Lockable.DRAWABLE_MANAGER)) {
                    pixmapFromBuffer(client, inputStream, outputStream);
                }
                break;
            case ClientOpcodes.FENCE_FROM_FD:
                try (XLock lock = client.xServer.lock(XServer.Lockable.DRAWABLE_MANAGER)) {
                    fenceFromFd(client, inputStream);
                }
                break;
            case ClientOpcodes.GET_SUPPORTED_MODIFIERS:
                try (XLock lock = client.xServer.lock(XServer.Lockable.WINDOW_MANAGER)) {
                    getSupportedModifiers(client, inputStream, outputStream);
                }
                break;
            case ClientOpcodes.PIXMAP_FROM_BUFFERS:
                try (XLock lock = client.xServer.lock(XServer.Lockable.WINDOW_MANAGER, XServer.Lockable.PIXMAP_MANAGER, XServer.Lockable.DRAWABLE_MANAGER)) {
                    pixmapFromBuffers(client, inputStream, outputStream);
                }
                break;
            default:
                throw new BadImplementation();
        }
    }

    @Override
    public void onFreeResource(XResource resource) {
        if (resource instanceof Pixmap) {
            Pixmap pixmap = (Pixmap)resource;
            DirectContent content = directContents.get(pixmap.id);
            if (content != null) {
                if (xServer != null && xServer.getRenderer() != null) {
                    xServer.getRenderer().removeDirectContent(content.window, pixmap.id);
                }
                directContents.remove(pixmap.id);
            }
        }    
    }
}
