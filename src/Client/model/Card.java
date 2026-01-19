package Client.model;

public class Card {
    private final int id;
    private final String name;
    private final int attack;
    private final int defense;
    private int health;
    private final int maxHealth;
    private int ownerId;

    public Card(int id, String name, int attack, int defense, int health, int maxHealth, int ownerId) {
        this.id = id;
        this.name = name;
        this.attack = attack;
        this.defense = defense;
        this.health = health;
        this.maxHealth = maxHealth;
        this.ownerId = ownerId;
    }

    public int getId() { return id; }
    public String getName() { return name; }
    public int getAttack() { return attack; }
    public int getDefense() { return defense; }
    public int getHealth() { return health; }
    public int getMaxHealth() { return maxHealth; }
    public int getOwnerId() { return ownerId; }

    public void setOwnerId(int ownerId) { this.ownerId = ownerId; }
    public void setHealth(int health) { this.health = health; }

    @Override
    public String toString() {
        return String.format("Card[id=%d, name='%s', AP=%d, DF=%d, HP=%d]",
                id, name, attack, defense, health);
    }
}