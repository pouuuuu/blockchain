// jsonReader.java - version sans images
package Client.jsonUtils;

import Client.model.Card;
import Client.model.Player;
import java.util.ArrayList;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

public class jsonReader {

    public jsonReader() {
    }

    public String getCommand(String json) {
        return extractValue(json, "cmd");
    }

    public int getAuthId(String json) {
        try {
            return Integer.parseInt(extractValue(json, "user_id"));
        } catch (NumberFormatException e) {
            return 0;
        }
    }

    public String getErrorMessage(String json) {
        return extractValue(json, "error");
    }

    public ArrayList<Player> parseConnectedPlayers(String json) {
        ArrayList<Player> list = new ArrayList<>();
        String dataContent = extractArrayContent(json, "data");
        if (!dataContent.isEmpty()) {
            ArrayList<String> objects = splitJsonObjects(dataContent);
            for (String obj : objects) {
                int id = Integer.parseInt(extractValue(obj, "user_id"));
                String name = extractValue(obj, "user_name");
                if (id != 0) {
                    Player p = new Player(id, name);
                    p.setConnected(true);
                    list.add(p);
                }
            }
        }
        return list;
    }

    public Card parseCard(String json) {
        try {
            int cardId = Integer.parseInt(extractValue(json, "card_id"));
            String name = extractValue(json, "cardName");
            int hp = Integer.parseInt(extractValue(json, "HP"));
            int ap = Integer.parseInt(extractValue(json, "AP"));
            int dp = Integer.parseInt(extractValue(json, "DP"));
            int maxHp = Integer.parseInt(extractValue(json, "max_HP"));
            int ownerId = Integer.parseInt(extractValue(json, "user_id"));

            // VERSION SANS IMAGE - 7 paramètres
            return new Card(cardId, name, ap, dp, hp, maxHp, ownerId);

        } catch (Exception e) {
            System.err.println("[JSON_Reader] Error parsing card: " + e.getMessage());
            return null;
        }
    }

    public ArrayList<Card> parseConnectedCards(String json) {
        ArrayList<Card> list = new ArrayList<>();
        String dataContent = extractArrayContent(json, "data");
        if (!dataContent.isEmpty()) {
            ArrayList<String> objects = splitJsonObjects(dataContent);
            for (String obj : objects) {
                Card c = parseCard(obj);
                if (c != null) {
                    list.add(c);
                }
            }
        }
        return list;
    }

    public int getTradeSenderId(String json) {
        String val = extractValue(json, "fromPlayerId");
        if (val.isEmpty()) return -1;
        return Integer.parseInt(val);
    }

    public String getTradeSenderName(String json) {
        return extractValue(json, "fromPlayerName");
    }

    public int getTradeOfferedCardId(String json) {
        return Integer.parseInt(extractValue(json, "cardId"));
    }

    public int getTradeRequestedCardId(String json) {
        return Integer.parseInt(extractValue(json, "traderCardId"));
    }

    public int getTradePlayerId1(String json) {
        String val = extractValue(json, "playerId");
        return Integer.parseInt(val);
    }

    public int getTradePlayerId2(String json) {
        String val = extractValue(json, "traderId");
        return Integer.parseInt(val);
    }

    public int getTradeCardId1(String json) {
        String val = extractValue(json, "yourCardId");
        return Integer.parseInt(val);
    }

    public int getTradeCardId2(String json) {
        String val = extractValue(json, "traderCardId");
        return Integer.parseInt(val);
    }

    public int getFightAttackerId(String json) {
        String val = extractValue(json, "fromPlayerId");
        return Integer.parseInt(val);
    }

    public int getFightDefenderCardId(String json) {
        String val = extractValue(json, "opponentCardId");
        return Integer.parseInt(val);
    }

    public int getFightAttackerCardId(String json) {
        String val = extractValue(json, "cardId");
        return Integer.parseInt(val);
    }

    public int getFightWinnerId(String json) {
        String val = extractValue(json, "winnerPlayerId");
        if (val.isEmpty()) val = extractValue(json, "winnerId");
        return Integer.parseInt(val);
    }

    public int getFightLoserId(String json) {
        String val = extractValue(json, "loserPlayerId");
        if (val.isEmpty()) val = extractValue(json, "loserId");
        return Integer.parseInt(val);
    }

    public int getFightWinnerCardId(String json) {
        String val = extractValue(json, "winnerCardId");
        if (val.isEmpty()) val = extractValue(json, "winner_card_id");
        return Integer.parseInt(val);
    }

    public int getFightLoserCardId(String json) {
        String val = extractValue(json, "loserCardId");
        if (val.isEmpty()) val = extractValue(json, "loser_card_id");
        return Integer.parseInt(val);
    }

    public int getFightWinnerHp(String json) {
        String val = extractValue(json, "winnerCardHp");
        return Integer.parseInt(val);
    }

    private String extractValue(String json, String key) {
        Pattern p = Pattern.compile("\"" + key + "\"\\s*:\\s*\"?([^,\"}]+)\"?");
        Matcher m = p.matcher(json);
        return m.find() ? m.group(1) : "";
    }

    private ArrayList<String> splitJsonObjects(String t) {
        ArrayList<String> l = new ArrayList<>();
        int lvl = 0;
        StringBuilder sb = new StringBuilder();
        for (char c : t.toCharArray()) {
            if (c == '{') lvl++;
            if (c == '}') lvl--;
            if (c == ',' && lvl == 0) {
                l.add(sb.toString());
                sb = new StringBuilder();
            } else {
                sb.append(c);
            }
        }
        if (sb.length() > 0) l.add(sb.toString());
        return l;
    }

    private String extractArrayContent(String json, String key) {
        int keyIndex = json.indexOf("\"" + key + "\"");
        if (keyIndex == -1) return "";
        int startBracket = json.indexOf("[", keyIndex);
        if (startBracket == -1) return "";
        int endBracket = json.lastIndexOf("]");
        if (endBracket > startBracket) {
            return json.substring(startBracket + 1, endBracket);
        }
        return "";
    }
}