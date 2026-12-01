package com.winlator.cmod.xconnector;

import android.util.SparseArray;

import androidx.annotation.Keep;

import java.io.IOException;
import java.nio.ByteBuffer;

public class XConnectorEpoll implements Runnable {
    private final ConnectionHandler connectionHandler;
    private final RequestHandler requestHandler;
    private final int epollFd;
    private final int serverFd;
    private final int shutdownFd;
    private volatile Thread epollThread;
    private volatile boolean running = false;
    private boolean multithreadedClients = false;
    private boolean canReceiveAncillaryMessages = false;
    private int initialInputBufferCapacity = 4096;
    private int initialOutputBufferCapacity = 4096;
    private final SparseArray<Client> connectedClients = new SparseArray<>();

    static {
        System.loadLibrary("winlator");
    }

    public XConnectorEpoll(UnixSocketConfig socketConfig, ConnectionHandler connectionHandler, RequestHandler requestHandler) {
        this.connectionHandler = connectionHandler;
        this.requestHandler = requestHandler;

        serverFd = createAFUnixSocket(socketConfig.path);
        if (serverFd < 0) {
            throw new RuntimeException("Failed to create an AF_UNIX socket.");
        }

        epollFd = createEpollFd();
        if (epollFd < 0) {
            closeFd(serverFd);
            throw new RuntimeException("Failed to create epoll fd.");
        }

        if (!addFdToEpoll(epollFd, serverFd)) {
            closeFd(serverFd);
            closeFd(epollFd);
            throw new RuntimeException("Failed to add server fd to epoll.");
        }

        shutdownFd = createEventFd();
        if (!addFdToEpoll(epollFd, shutdownFd)) {
            closeFd(serverFd);
            closeFd(shutdownFd);
            closeFd(epollFd);
            throw new RuntimeException("Failed to add shutdown fd to epoll.");
        }

        epollThread = new Thread(this);
    }

    public synchronized void start() {
        if (running || epollThread == null) return;
        running = true;
        epollThread.start();
    }

    public void stop() {
        Thread thread;
        boolean signalShutdown;
        boolean shutdownBeforeStart;
        synchronized (this) {
            thread = epollThread;
            if (thread == null) return;
            signalShutdown = running;
            running = false;
            shutdownBeforeStart = thread.getState() == Thread.State.NEW;
            if (shutdownBeforeStart) epollThread = null;
        }

        if (shutdownBeforeStart) {
            shutdown();
            return;
        }

        if (signalShutdown) requestShutdown();

        boolean calledFromClientWorker = false;
        Thread currentThread = Thread.currentThread();
        synchronized (connectedClients) {
            for (int i = 0; i < connectedClients.size(); i++) {
                if (connectedClients.valueAt(i).pollThread == currentThread) {
                    calledFromClientWorker = true;
                    break;
                }
            }
        }
        if (currentThread == thread || calledFromClientWorker) return;

        boolean interrupted = false;
        while (thread.isAlive()) {
            try {
                thread.join();
            }
            catch (InterruptedException e) {
                interrupted = true;
            }
        }

        synchronized (this) {
            if (epollThread == thread) epollThread = null;
        }
        if (interrupted) Thread.currentThread().interrupt();
    }

    @Override
    public void run() {
        try {
            while (running && doEpollIndefinitely(epollFd, serverFd, !multithreadedClients));
        }
        finally {
            try {
                shutdown();
            }
            finally {
                running = false;
                if (epollThread == Thread.currentThread()) epollThread = null;
            }
        }
    }

    @Keep
    private void handleNewConnection(int fd) {
        final Client client = new Client(this, new ClientSocket(fd));
        client.connected = true;
        if (multithreadedClients) {
            client.shutdownFd = createEventFd();
            if (client.shutdownFd < 0) {
                client.connected = false;
                closeFd(fd);
                return;
            }
            client.pollThread = new Thread(() -> {
                try {
                    connectionHandler.handleNewConnection(client);
                    while (client.connected && waitForSocketRead(client.clientSocket.fd, client.shutdownFd));
                }
                finally {
                    if (client.connected) killConnection(client);
                }
            });
            synchronized (connectedClients) {
                connectedClients.put(fd, client);
                client.pollThread.start();
            }
        }
        else {
            synchronized (connectedClients) {
                connectedClients.put(fd, client);
            }
            connectionHandler.handleNewConnection(client);
        }
    }

    @Keep
    private void handleExistingConnection(int fd) {
        Client client;
        synchronized (connectedClients) {
            client = connectedClients.get(fd);
        }
        if (client == null) return;

        XInputStream inputStream = client.getInputStream();
        try {
            if (inputStream != null) {
                if (inputStream.readMoreData(canReceiveAncillaryMessages) > 0) {
                    int activePosition = 0;
                    while (running && requestHandler.handleRequest(client)) activePosition = inputStream.getActivePosition();
                    inputStream.setActivePosition(activePosition);
                }
                else killConnection(client);
            }
            else requestHandler.handleRequest(client);
        }
        catch (IOException e) {
            killConnection(client);
        }
    }

    public Client getClient(int fd) {
        synchronized (connectedClients) {
            return connectedClients.get(fd);
        }
    }

    public void killConnection(Client client) {
        synchronized (client) {
            if (!client.connected) return;
            client.connected = false;
        }
        if (multithreadedClients) {
            Thread pollThread = client.pollThread;
            if (pollThread != null && Thread.currentThread() != pollThread) {
                pollThread.interrupt();
                if (client.shutdownFd >= 0) client.requestShutdown();

                boolean interrupted = false;
                while (pollThread.isAlive()) {
                    try {
                        pollThread.join();
                    }
                    catch (InterruptedException e) {
                        interrupted = true;
                    }
                }

                client.pollThread = null;
                if (interrupted) Thread.currentThread().interrupt();
            }
            if (client.shutdownFd >= 0) closeFd(client.shutdownFd);
        }
        else removeFdFromEpoll(epollFd, client.clientSocket.fd);

        try {
            connectionHandler.handleConnectionShutdown(client);
        }
        finally {
            client.clientSocket.closeAncillaryFds();
            closeFd(client.clientSocket.fd);
            synchronized (connectedClients) {
                connectedClients.remove(client.clientSocket.fd);
            }
        }
    }

    private void shutdown() {
        RuntimeException callbackFailure = null;
        Error callbackError = null;
        try {
            while (true) {
                Client client;
                synchronized (connectedClients) {
                    int count = connectedClients.size();
                    if (count == 0) break;
                    client = connectedClients.valueAt(count - 1);
                }
                try {
                    killConnection(client);
                }
                catch (RuntimeException e) {
                    if (callbackFailure == null) callbackFailure = e;
                }
                catch (Error e) {
                    if (callbackError == null) callbackError = e;
                }
            }
        }
        finally {
            removeFdFromEpoll(epollFd, serverFd);
            removeFdFromEpoll(epollFd, shutdownFd);
            closeFd(serverFd);
            closeFd(shutdownFd);
            closeFd(epollFd);
        }

        if (callbackError != null) throw callbackError;
        if (callbackFailure != null) throw callbackFailure;
    }

    public int getInitialInputBufferCapacity() {
        return initialInputBufferCapacity;
    }

    public void setInitialInputBufferCapacity(int initialInputBufferCapacity) {
        if (initialInputBufferCapacity <= 0) throw new IllegalArgumentException("Initial input capacity must be positive.");
        if (running) throw new IllegalStateException("Input capacity cannot change while the connector is running.");
        this.initialInputBufferCapacity = initialInputBufferCapacity;
    }

    public int getInitialOutputBufferCapacity() {
        return initialOutputBufferCapacity;
    }

    public void setInitialOutputBufferCapacity(int initialOutputBufferCapacity) {
        if (initialOutputBufferCapacity <= 0) throw new IllegalArgumentException("Initial output capacity must be positive.");
        if (running) throw new IllegalStateException("Output capacity cannot change while the connector is running.");
        this.initialOutputBufferCapacity = initialOutputBufferCapacity;
    }

    public boolean isMultithreadedClients() {
        return multithreadedClients;
    }

    public void setMultithreadedClients(boolean multithreadedClients) {
        this.multithreadedClients = multithreadedClients;
    }

    public boolean isCanReceiveAncillaryMessages() {
        return canReceiveAncillaryMessages;
    }

    public void setCanReceiveAncillaryMessages(boolean canReceiveAncillaryMessages) {
        this.canReceiveAncillaryMessages = canReceiveAncillaryMessages;
    }

    private void requestShutdown() {
        try {
            ByteBuffer data = ByteBuffer.allocateDirect(8);
            data.asLongBuffer().put(1);
            (new ClientSocket(shutdownFd)).write(data);
        }
        catch (IOException e) {}
    }

    public static native void closeFd(int fd);

    private native int createEpollFd();

    private native int createEventFd();

    private native boolean doEpollIndefinitely(int epollFd, int serverFd, boolean addClientToEpoll);

    private native boolean addFdToEpoll(int epollFd, int fd);

    private native void removeFdFromEpoll(int epollFd, int fd);

    private native boolean waitForSocketRead(int clientFd, int shutdownFd);

    private native int createAFUnixSocket(String path);
}