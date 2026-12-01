package com.winlator.cmod.xserver;

import com.winlator.cmod.xconnector.Client;
import com.winlator.cmod.xconnector.ConnectionHandler;

public class XClientConnectionHandler implements ConnectionHandler {
    private final XServer xServer;

    public XClientConnectionHandler(XServer xServer) {
        this.xServer = xServer;
    }

    @Override
    public void handleNewConnection(Client client) {
        client.createIOStreams();
        xServer.lockRequestProcessing();
        try {
            client.setTag(new XClient(xServer, client.getInputStream(), client.getOutputStream(), client.clientSocket.fd));
        }
        finally {
            xServer.unlockRequestProcessing();
        }
    }

    @Override
    public void handleConnectionShutdown(Client client) {
        xServer.lockRequestProcessing();
        try {
            ((XClient)client.getTag()).freeResources();
        }
        finally {
            xServer.unlockRequestProcessing();
        }
    }
}