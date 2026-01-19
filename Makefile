ifeq ($(filter help,$(MAKECMDGOALS)),)
ifneq ($(filter server run run-hot run-cold stop valgrind debug test-blockchain,$(MAKECMDGOALS)),)
ifneq ($(findstring s,$(MAKEFLAGS)),s)
$(error Utilise: make -s <cible serveur>)
endif
endif

ifneq ($(filter compile run-c bot setup clean-client,$(MAKECMDGOALS)),)
ifneq ($(findstring c,$(MAKEFLAGS)),c)
$(error Utilise: make -c <cible client>)
endif
endif
endif



CC = gcc
CFLAGS = -Wall -Wextra -g -O2
LDFLAGS = -lpthread -lpq -lssl -lcrypto

SRC_DIR = src/Serveur
NETWORK_DIR = $(SRC_DIR)/network_serveur
DATA_DIR = $(SRC_DIR)/data
BIN_DIR = bin

SERV_SRCS = \
	$(NETWORK_DIR)/server_main.c \
	$(NETWORK_DIR)/server.c \
	$(NETWORK_DIR)/socket_utils.c \
	$(NETWORK_DIR)/server_trade.c \
	$(NETWORK_DIR)/server_fight.c \
	$(NETWORK_DIR)/json_utils.c \
	$(DATA_DIR)/database.c \
	$(DATA_DIR)/blockchain.c \
	$(DATA_DIR)/blockchain_db.c

SERV_OBJS = $(SERV_SRCS:.c=.o)
SERV_EXEC = $(BIN_DIR)/server

INCLUDES = -I/usr/include/postgresql -I$(SRC_DIR)

server: $(SERV_EXEC)

$(SERV_EXEC): $(SERV_OBJS)
	@mkdir -p $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)
	@echo "Serveur compilé : $(SERV_EXEC)"

%.o: %.c
	$(CC) $(CFLAGS) $(INCLUDES) -c $< -o $@

run: server
	./$(SERV_EXEC)

run-hot: run

run-cold: server
	@echo "Mode COLD : nouvelle blockchain"
	@read -p "Confirmer ? (y/N): " -n 1 -r; \
	echo; \
	if [[ $$REPLY =~ ^[Yy]$$ ]]; then \
		psql -h linserv-info-01.campus.unice.fr -U le403572 -d le403572 \
		-c "DROP TABLE IF EXISTS blockchain CASCADE;" 2>/dev/null || true; \
		./$(SERV_EXEC); \
	else \
		echo "Annulé"; \
	fi


	


valgrind: server
	valgrind --leak-check=full --show-leak-kinds=all ./$(SERV_EXEC)


-include config.mk

JAVAFX_PATH ?= /path/to/javafx-sdk/lib

MAIN_CLASS = Client.app.Main
SRC_CLIENT = src
OUT_DIR = bin-client

JAVAC = javac
JAVA = java
FX_MODULES = javafx.controls,javafx.fxml,javafx.graphics

SOURCES := $(shell find $(SRC_CLIENT) -name "*.java")

compile:
	@mkdir -p $(OUT_DIR)
	$(JAVAC) -d $(OUT_DIR) \
	--module-path "$(JAVAFX_PATH)" \
	--add-modules $(FX_MODULES) \
	$(SOURCES)

run-c: compile
	$(JAVA) --module-path "$(JAVAFX_PATH)" \
	--add-modules $(FX_MODULES) \
	-cp $(OUT_DIR) \
	$(MAIN_CLASS)

bot: compile
	$(JAVA) --module-path "$(JAVAFX_PATH)" \
	--add-modules $(FX_MODULES) \
	-cp $(OUT_DIR) \
	Client.app.BotApp $(NAME)

setup:
	@echo "JAVAFX_PATH = $(PATH)" > config.mk
	@echo "Chemin JavaFX enregistré"

clean-client:
	rm -rf $(OUT_DIR)
	rm -f config.mk




help:
	@echo "Serveur (C) : commandes en make -s"
	@echo "  make -s server        - Compile le serveur"
	@echo "  make -s run           - Exécute le serveur (blockchain existante)"
	@echo "  make -s run-cold      - Supprime et recrée la blockchain"
	@echo "  make -s valgrind      - Lancer le serveur sous valgrind"
	@echo ""
	@echo "Client Java/JavaFX : commandes en make -c"
	@echo "  make -c compile       - Compile les sources JavaFX"
	@echo "  make -c run-c         - Lancer l'application client"
	@echo "  make -c bot NAME=xxx  - Lancer le bot avec un nom"
	@echo "  make -c setup         - Enregistrer le chemin JavaFX"
	@echo "  make -c clean-client  - Nettoyer les fichiers compilés"

.PHONY: server run run-hot run-cold stop valgrind debug \
        compile run-c bot setup clean-client help
