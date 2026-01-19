# README

Le serveur et les clients se lance via un makefile :

## Lancer le serveur via le makefile :

Il faut d'abord compiler le serveur : 
```
make -s server
```

Puis le lancer :
```
make -s run
```

## Lancer un client via le makefile :

### Lancer un client joueur :

```
make run-c
```

### Lancer un client "bot" (qui accepte automatiquement les échanges et les combats) :
Nom générique (Bot) :
```
make bot
```

Nom personnalisé :
```
make bot $NAME="NOM_DU_BOT"
```

## Connecter le client au serveur : 
La définition de l'ip du serveur se fait en static dans `src/Client/network/ServerConnection` : 
```
private  static  final  String  SERVER_IP  =  "MON_IP";
```

## Architecture :
Un fichier src qui contient Serveur et Client :
### Serveur :
Divisé en 2 packages :
	data : gère la BDD et la Blockchain
	network_serveur : gère la connexion aux clients et la logique serveur

### Client :
Divisé en 6 packages :
	app : contient les fichiers nécessaires au lancement d'un client
	controller : contient la partie controller du MVC (lien entre le model et la vue)
	jsonUtils : contient les outils json permettant de construire et lire les json enchangés avec le serveur
	model : contient les classes objets permettant de construire le jeu
	network : contient les outils nécessaires a la connexion au serveur
	view : contient les interface utilisateurs et les ViewModel