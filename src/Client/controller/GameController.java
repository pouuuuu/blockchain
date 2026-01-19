package Client.controller;

import Client.jsonUtils.jsonReader;
import javafx.stage.Stage;
import Client.model.Player;
import Client.model.Card;
import Client.model.GameState;
import Client.network.ServerConnection;
import Client.view.CardViewModel;
import Client.view.PlayerViewModel;
import Client.view.ViewManager;

import java.util.ArrayList;

public class GameController {
    private final GameState gameState;
    private ViewManager viewManager;
    private ServerConnection serverConnection;
    private ArrayList<GameObserver> observers;
    private final jsonReader jsonReader;
    private String pendingPlayerName;
    private boolean isBot;
    private int selectedMyCardId = -1;
    private int selectedOpponentId = -1;
    private int selectedOpponentCardId = -1;

    public GameController(Stage stage) {
        this(stage, false);
    }

    public GameController(Stage stage, boolean isBot) {
        this.isBot = isBot;
        this.gameState = new GameState();
        this.observers = new ArrayList<>();
        this.jsonReader = new jsonReader();

        if (stage != null) {
            this.viewManager = new ViewManager(stage, this);
            this.viewManager.showLoginView();
            stage.setMaximized(true);
            if (isBot) {
                stage.setTitle("BOT VIEW - " + (this.pendingPlayerName != null ? this.pendingPlayerName : "Bot"));
            }
        }
    }

    public boolean isBot() {
        return isBot;
    }

    public void selectMyCard(int cardId) {
        this.selectedMyCardId = cardId;
        notifyObservers();
    }

    public void selectOpponent(int playerId) {
        this.selectedOpponentId = playerId;
        this.selectedOpponentCardId = -1;
        notifyObservers();
    }

    public void selectOpponentCard(int cardId) {
        this.selectedOpponentCardId = cardId;
        notifyObservers();
    }

    public void clearSelections() {
        this.selectedMyCardId = -1;
        this.selectedOpponentId = -1;
        this.selectedOpponentCardId = -1;
        notifyObservers();
    }

    public CardViewModel getSelectedMyCard() {
        if (selectedMyCardId == -1) return null;
        Player me = gameState.getCurrentPlayer();
        if (me == null) return null;
        for (Card card : me.getHand().getCards()) {
            if (card.getId() == selectedMyCardId) {
                return new CardViewModel(card.getId(), card.getName(),
                        card.getAttack(), card.getDefense(),
                        card.getHealth(), card.getMaxHealth());
            }
        }
        return null;
    }

    public PlayerViewModel getSelectedOpponent() {
        if (selectedOpponentId == -1) return null;
        for (Player player : gameState.getConnectedPlayers()) {
            if (player.getId() == selectedOpponentId) {
                return new PlayerViewModel(player.getId(), player.getName(),
                        player.getCardCount(), 10,
                        convertCards(player.getHand().getCards()));
            }
        }
        return null;
    }

    public CardViewModel getSelectedOpponentCard() {
        if (selectedOpponentId == -1 || selectedOpponentCardId == -1) return null;
        Player opponent = gameState.getPlayerById(selectedOpponentId);
        if (opponent == null) return null;
        for (Card card : opponent.getHand().getCards()) {
            if (card.getId() == selectedOpponentCardId) {
                return new CardViewModel(card.getId(), card.getName(),
                        card.getAttack(), card.getDefense(),
                        card.getHealth(), card.getMaxHealth());
            }
        }
        return null;
    }

    public void sendCreateCard(String name, int atk, int def, int hp) {
        if (checkConn()) serverConnection.sendCreateCardRequest(name, atk, def, hp);
    }

    public void sendTradeCard(int myCardId, int opponentId, int opponentCardId) {
        if(checkConn()) serverConnection.sendTradeRequest(myCardId, opponentId, opponentCardId);
    }

    public void sendFightCard(int myCardId, int opponentId, int opponentCardId) {
        if(checkConn()) serverConnection.sendFightRequest(myCardId, opponentId, opponentCardId);
    }

    public boolean connect(String playerName) {
        if (playerName == null || playerName.trim().isEmpty()) return false;
        this.pendingPlayerName = playerName;
        this.serverConnection = new ServerConnection(this);
        return this.serverConnection.connect(playerName);
    }

    public void processServerMessage(String json) throws InterruptedException {
        String cmd = jsonReader.getCommand(json);
        switch (cmd) {
            case "AUTH_OK":
                int id = jsonReader.getAuthId(json);
                if (serverConnection != null) {
                    serverConnection.setPlayerId(id);
                }
                handleConnection(id);
                if (isBot) {
                    generateStarterDeck();
                }
                break;
            case "CONNECTED_PLAYERS": {
                ArrayList<Player> serverList = jsonReader.parseConnectedPlayers(json);
                synchronizePlayers(serverList);
                break;
            }
            case "CONNECTED_PLAYERS_CARDS": {
                ArrayList<Card> cards = jsonReader.parseConnectedCards(json);
                for (Card c : cards) {
                    distributeCard(c);
                }
                break;
            }
            case "CREATE_CARD_OK": {
                Card c = jsonReader.parseCard(json);
                if (c != null) {
                    handleCreateCard(c);
                }
                break;
            }
            case "TRADE_REQUEST": {
                handleTradeRequest(json);
                break;
            }
            case "TRADE_ACCEPTED": {
                handleTrade(json);
                break;
            }
            case "FIGHT_REQUEST": {
                handleFightRequest(json);
                break;
            }
            case "FIGHT_RESULT": {
                handleFightResult(json);
                break;
            }
            case "ERROR":
                String err = jsonReader.getErrorMessage(json);
                onError(err);
                break;
            default:
                System.out.println("[CTRL] Unknown command: " + cmd);
        }
    }

    private void handleConnection(int playerId) {
        javafx.application.Platform.runLater(() -> {
            if (serverConnection != null) {
                serverConnection.setPlayerId(playerId);
            }
            Player me = new Player(playerId, pendingPlayerName);
            me.setConnected(true);
            gameState.setCurrentPlayer(me);
            if (viewManager != null) {
                viewManager.setConnected(true);
            }
            notifyObservers();
        });
    }

    private void handleCreateCard(Card card) {
        if (gameState.getCurrentPlayer() != null) {
            gameState.getCurrentPlayer().getHand().addCard(card);
            notifyObservers();
        }
    }

    private void handleTradeRequest(String json) {
        try {
            int traderId = jsonReader.getTradeSenderId(json);
            String traderName = jsonReader.getTradeSenderName(json);
            int myCardId = jsonReader.getTradeRequestedCardId(json);
            int traderCardId = jsonReader.getTradeOfferedCardId(json);
            if (isBot) {
                serverConnection.sendTradeResponse(true, traderId, myCardId, traderCardId);
                return;
            }
            String msg = "ECHANGE PROPOSÉ par " + traderName + "\n" +
                    "Il te donne " + gameState.getPlayerById(traderId).getHand().getCardById(traderCardId).getName() + " (#" + traderCardId + ")\n" +
                    "Contre " + gameState.getCurrentPlayer().getHand().getCardById(myCardId).getName() + " (#" + myCardId + ")";
            if (viewManager.getGameBoardView() != null) {
                viewManager.getGameBoardView().showTradePopup(
                        msg,
                        () -> serverConnection.sendTradeResponse(true, traderId, myCardId, traderCardId),
                        () -> serverConnection.sendTradeResponse(false, traderId, myCardId, traderCardId)
                );
            }
        } catch (Exception e) {
            System.err.println("[CTRL] Error handling trade request: " + e.getMessage());
        }
    }

    private void handleTrade(String json) {
        int id1 = jsonReader.getTradePlayerId1(json);
        int id2 = jsonReader.getTradePlayerId2(json);
        int cardId1 = jsonReader.getTradeCardId1(json);
        int cardId2 = jsonReader.getTradeCardId2(json);
        Player p1 = resolvePlayer(id1);
        Player p2 = resolvePlayer(id2);
        if (p1 == null || p2 == null) {
            System.err.println("[TRADE ERROR] Impossible de trouver les joueurs (ID " + id1 + " ou " + id2 + ")");
            return;
        }
        Card c1 = p1.getHand().getCardById(cardId1);
        Card c2 = p2.getHand().getCardById(cardId2);
        if (c1 == null || c2 == null) {
            System.err.println("[TRADE ERROR] Can't find cards for trade");
            return;
        }
        p1.getHand().removeCard(c1);
        p2.getHand().removeCard(c2);
        c1.setOwnerId(p2.getId());
        c2.setOwnerId(p1.getId());
        p1.getHand().addCard(c2);
        p2.getHand().addCard(c1);
        clearSelections();
        notifyObservers();
        int myId = gameState.getCurrentPlayer().getId();
        if (myId == id1 || myId == id2) {
            String otherName = (myId == id1) ? p2.getName() : p1.getName();
            if (viewManager.getGameBoardView() != null) {
                viewManager.getGameBoardView().showSuccessPopup("Échange effectué avec " + otherName + " !");
            }
        }
    }

    private void handleFightRequest(String json) {
        try {
            int attackerId = jsonReader.getFightAttackerId(json);
            int myCardId = jsonReader.getFightDefenderCardId(json);
            int attackerCardId = jsonReader.getFightAttackerCardId(json);
            Player attacker = gameState.getPlayerById(attackerId);
            String attackerName = attacker.getName();
            Card myCard = null;
            if (gameState.getCurrentPlayer() != null) {
                myCard = gameState.getCurrentPlayer().getHand().getCardById(myCardId);
            }
            String myCardName = myCard.getName();
            Card attackerCard = attacker.getHand().getCardById(attackerCardId);
            String attackerCardName = attackerCard.getName();
            if (isBot) {
                serverConnection.sendFightResponse(true, attackerId, myCardId, attackerCardId);
                return;
            }
            String msg = "COMBAT\n" +
                    attackerName + " attaque votre " + myCardName + "\n" +
                    "avec son " + attackerCardName + " !";
            if (viewManager != null && viewManager.getGameBoardView() != null) {
                viewManager.getGameBoardView().showFightPopup(
                        msg,
                        () -> serverConnection.sendFightResponse(true, attackerId, myCardId, attackerCardId),
                        () -> serverConnection.sendFightResponse(false, attackerId, myCardId, attackerCardId)
                );
            }
        } catch (Exception e) {
            System.err.println("[CTRL] Error reading fight request : " + e.getMessage());
            e.printStackTrace();
        }
    }

    private void handleFightResult(String json) {
        try {
            int winnerId = jsonReader.getFightWinnerId(json);
            int loserId = jsonReader.getFightLoserId(json);
            int winnerCardId = jsonReader.getFightWinnerCardId(json);
            int loserCardId = jsonReader.getFightLoserCardId(json);
            int life = jsonReader.getFightWinnerHp(json);
            if (winnerId == -1 || loserId == -1) {
                System.err.println("[ERROR] Incomplete datas");
                return;
            }
            Player winner = resolvePlayer(winnerId);
            Player loser = resolvePlayer(loserId);
            if (winner == null || loser == null) {
                System.err.println("[ERROR] Missing players (W:" + winnerId + ", L:" + loserId + ")");
                return;
            }
            Card winnerCard = winner.getHand().getCardById(winnerCardId);
            Card loserCard = loser.getHand().getCardById(loserCardId);
            int oldHp = winnerCard.getHealth();
            if (loserCard != null) {
                loser.getHand().removeCard(loserCard);
            }
            int newHp = life;
            winnerCard.setHealth(newHp);
            if (newHp <= 0) {
                winner.getHand().removeCard(winnerCard);
            }
            clearSelections();
            notifyObservers();
            if (viewManager != null && viewManager.getGameBoardView() != null && !isBot) {
                int myId = gameState.getCurrentPlayer().getId();
                String msg;
                if (myId == winnerId) {
                    msg = "VICTOIRE !\n" +
                            "Votre " + winnerCard.getName() + " a gagné !\n" +
                            "Elle subit " + (oldHp - life) + " dégâts.\n" +
                            "L'adversaire a perdu sa carte.";
                    viewManager.getGameBoardView().showSuccessPopup(msg);
                } else if (myId == loserId) {
                    msg = "DÉFAITE...\n" +
                            "Votre " + (loserCard != null ? loserCard.getName() : "Carte") + " a été détruite\n" +
                            "par " + winner.getName() + ".";
                    viewManager.getGameBoardView().showErrorPopup(msg);
                } else {
                    msg = "COMBAT TERMINÉ\n" + winner.getName() + " a vaincu " + loser.getName();
                    viewManager.getGameBoardView().showInfoPopup(msg, "#607D8B");
                }
            }
        } catch (Exception e) {
            System.err.println("[CTRL] Erreur dans handleFightResult: " + e.getMessage());
            e.printStackTrace();
        }
    }

    private Player resolvePlayer(int id) {
        if (gameState.getCurrentPlayer() != null && gameState.getCurrentPlayer().getId() == id) {
            return gameState.getCurrentPlayer();
        }
        return gameState.getPlayerById(id);
    }

    private boolean checkConn() {
        if (serverConnection != null && serverConnection.isConnected()) return true;
        onError("Not connected.");
        return false;
    }

    public void onError(String msg) {
        for(GameObserver o : observers) o.onError(msg);
    }

    public void addObserver(GameObserver o) {
        observers.add(o);
    }

    private void notifyObservers() {
        for(GameObserver o : observers) o.onGameStateChanged(gameState);
    }

    public PlayerViewModel getCurrentPlayerViewModel() {
        Player p = gameState.getCurrentPlayer();
        if(p==null) return null;
        return new PlayerViewModel(p.getId(), p.getName(), p.getCardCount(), 10, convertCards(p.getHand().getCards()));
    }

    public ArrayList<PlayerViewModel> getOtherPlayersViewModels() {
        ArrayList<PlayerViewModel> res = new ArrayList<>();
        if (gameState.getCurrentPlayer() == null) return res;
        for(Player p : gameState.getConnectedPlayers()) {
            if(p.getId() != gameState.getCurrentPlayer().getId()) {
                res.add(new PlayerViewModel(p.getId(), p.getName(), p.getCardCount(), 10, convertCards(p.getHand().getCards())));
            }
        }
        return res;
    }

    private void distributeCard(Card card) {
        int ownerId = card.getOwnerId();
        if (gameState.getCurrentPlayer() != null && gameState.getCurrentPlayer().getId() == ownerId) {
            gameState.getCurrentPlayer().getHand().addCard(card);
            notifyObservers();
            return;
        }
        for (Player p : gameState.getConnectedPlayers()) {
            if (p.getId() == ownerId) {
                p.getHand().addCard(card);
                notifyObservers();
                return;
            }
        }
    }

    private ArrayList<CardViewModel> convertCards(ArrayList<Card> cards) {
        ArrayList<CardViewModel> res = new ArrayList<>();
        if (cards != null) {
            for (Card c : cards) {
                res.add(new CardViewModel(c.getId(), c.getName(), c.getAttack(), c.getDefense(),
                        c.getHealth(), c.getMaxHealth()));
            }
        }
        return res;
    }

    private void synchronizePlayers(ArrayList<Player> serverPlayers) {
        ArrayList<Player> localPlayers = gameState.getConnectedPlayers();
        Player me = gameState.getCurrentPlayer();
        for (Player serverPlayer : serverPlayers) {
            if (me != null && serverPlayer.getId() == me.getId()) continue;
            boolean existsLocally = false;
            for (Player localPlayer : localPlayers) {
                if (localPlayer.getId() == serverPlayer.getId()) {
                    existsLocally = true;
                    break;
                }
            }
            if (!existsLocally) {
                localPlayers.add(serverPlayer);
            }
        }
        notifyObservers();
    }

    private void generateStarterDeck() {
        try {
            sendCreateCard("Dragon", 60, 30, 100);
            Thread.sleep(100);
            sendCreateCard("Chevalier", 40, 50, 100);
            Thread.sleep(100);
            sendCreateCard("Magicien", 70, 20, 80);
        } catch (InterruptedException e) {
            e.printStackTrace();
        }
    }

    public void startDebugMode(String name) {
        Player p = new Player(999, name + " (Test)");
        gameState.setCurrentPlayer(p);
        viewManager.setConnected(true);
        notifyObservers();
    }
}