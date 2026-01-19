package Client.view;

public class CardViewModel {
    private final int id;
    private final String name;
    private final int attack;
    private final int defense;
    private int health;
    private final int maxHealth;

    public CardViewModel(int id, String name, int attack, int defense, int health, int maxHealth) {
        this.id = id;
        this.name = name;
        this.attack = attack;
        this.defense = defense;
        this.health = health;
        this.maxHealth = maxHealth;
    }

    public int getId() { return id; }
    public String getName() { return name; }
    public int getAttack() { return attack; }
    public int getDefense() { return defense; }
    public int getHealth() { return health; }
    public int getMaxHealth() { return maxHealth; }
}