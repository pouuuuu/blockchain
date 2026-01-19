package Client.utils;

import java.io.File;
import java.util.ArrayList;
import java.util.List;
import java.util.Random;

public class ImageManager {
    private static final String IMAGE_DIR = "src/Client/images/";
    private static final List<String> availableImages = new ArrayList<>();
    private static final Random random = new Random();

    static {
        // Liste des images disponibles (tu peux ajouter d'autres formats)
        String[] imageNames = {
                "card1.jpg", "card2.jpg", "card3.jpg", "card4.jpg", "card5.jpg",
                "card6.jpg", "card7.jpg", "card8.jpg", "card9.jpg", "card10.jpg",
                "dragon.jpg", "knight.jpg", "wizard.jpg", "monster.jpg", "beast.jpg"
        };

        // Vérifier quelles images existent réellement
        for (String imageName : imageNames) {
            File imageFile = new File(IMAGE_DIR + imageName);
            if (imageFile.exists()) {
                availableImages.add(imageName);
            }
        }

        // Si aucune image n'est trouvée, on ajoute une valeur par défaut
        if (availableImages.isEmpty()) {
            System.out.println("[WARNING] Aucune image trouvée dans " + IMAGE_DIR);
            availableImages.add("default.jpg");
        }
    }

    public static List<String> getAvailableImages() {
        return new ArrayList<>(availableImages);
    }

    public static String getRandomImage() {
        if (availableImages.isEmpty()) {
            return "default.jpg";
        }
        return availableImages.get(random.nextInt(availableImages.size()));
    }

    public static String getImagePath(String imageName) {
        return IMAGE_DIR + imageName;
    }

    public static boolean isValidImage(String imageName) {
        return availableImages.contains(imageName);
    }
}