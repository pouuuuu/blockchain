package Client.network;

import Client.controller.GameController;
import Client.jsonUtils.jsonBuilder;
import java.io.*;
import java.net.Socket;
import java.net.InetSocketAddress;

public class ServerConnection {
    private static final String SERVER_IP = "172.24.48.203";
    private static final int SERVER_PORT = 8080;

    private Socket socket;
    private BufferedReader input;
    private PrintWriter output;
    private boolean connected;
    private jsonBuilder jsonBuilder;
    private String currentPlayerName;
    private int currentPlayerId;
    private GameController controller;

    public ServerConnection(GameController controller) {
        this.controller = controller;
        this.connected = false;
        this.jsonBuilder = new jsonBuilder();
    }

    public void setPlayerId(int id) {
        this.currentPlayerId = id;
    }

    public boolean connect(String playerName) {
        this.currentPlayerName = playerName;
        try {
            socket = new Socket();
            socket.connect(new InetSocketAddress(SERVER_IP, SERVER_PORT), 2000);
            input = new BufferedReader(new InputStreamReader(socket.getInputStream()));
            output = new PrintWriter(socket.getOutputStream(), true);
            connected = true;
            startListenerThread();
            sendJson(jsonBuilder.jsonAuth(playerName));
            return true;
        } catch (IOException e) {
            if (controller != null) {
                controller.onError("Connexion impossible : Serveur inaccessible.");
            }
            return false;
        }
    }

    private void startListenerThread() {
        Thread listener = new Thread(() -> {
            try {
                String message;
                while (connected && (message = input.readLine()) != null) {
                    controller.processServerMessage(message);
                }
            } catch (IOException e) {
                if (connected) {
                    controller.onError("Connection lost with server.");
                }
            } catch (InterruptedException e) {
                throw new RuntimeException(e);
            } finally {
                disconnect();
            }
        });
        listener.setDaemon(true);
        listener.start();
    }

    public void sendCreateCardRequest(String n, int a, int d, int h) {
        sendJson(jsonBuilder.jsonCreateCard(currentPlayerId, n, h, a, d));
    }

    public void sendTradeRequest(int m, int tp, int tc) {
        sendJson(jsonBuilder.jsonTradeRequest(currentPlayerId, m, String.valueOf(tp), tc));
    }

    public void sendTradeResponse(boolean accepted, int traderId, int myCardId, int theirCardId) {
        String json;
        if (accepted) {
            json = jsonBuilder.jsonTradeAccept(currentPlayerId, traderId, myCardId, theirCardId);
        } else {
            json = jsonBuilder.jsonTradeDeny(currentPlayerId, traderId, myCardId, theirCardId);
        }
        sendJson(json);
    }

    public void sendFightRequest(int myCard, int opponentId, int opponentCardId) {
        sendJson(jsonBuilder.jsonFightRequest(currentPlayerId, myCard, opponentId, opponentCardId));
    }

    public void sendFightResponse(boolean accepted, int requesterId, int myCardId, int enemyCardId) {
        String json;
        if (accepted) {
            json = jsonBuilder.jsonFightAccept(currentPlayerId);
        } else {
            json = jsonBuilder.jsonFightDeny(currentPlayerId);
        }
        sendJson(json);
    }

    private void sendJson(String json) {
        if (output != null) {
            output.println(json);
            if (output.checkError()) {
                controller.onError("Erreur réseau : Message non envoyé.");
            }
        }
    }

    public void disconnect() {
        connected = false;
        try { if (socket != null) socket.close(); } catch (Exception e) {}
    }

    public boolean isConnected() {
        return connected && socket != null && !socket.isClosed();
    }
}