#include "blockchain.h"
#include "database.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

// Vérifie si une blockchain existe dans la BDD
int blockchain_exists(PGconn *conn)
{
    const char *check_query =
        "SELECT EXISTS ("
        "SELECT 1 FROM information_schema.tables "
        "WHERE table_name = 'blockchain'"
        ")";

    PGresult *res = PQexec(conn, check_query);
    if (PQresultStatus(res) != PGRES_TUPLES_OK)
    {
        PQclear(res);
        return 0;
    }

    int exists = strcmp(PQgetvalue(res, 0, 0), "t") == 0;
    PQclear(res);

    // Si la table existe, vérifier si elle contient des données
    if (exists)
    {
        const char *count_query = "SELECT COUNT(*) FROM blockchain";
        res = PQexec(conn, count_query);
        if (PQresultStatus(res) == PGRES_TUPLES_OK)
        {
            int count = atoi(PQgetvalue(res, 0, 0));
            PQclear(res);
            return count > 0;
        }
        PQclear(res);
    }

    return 0;
}

// Crée la table blockchain si elle n'existe pas
int create_blockchain_table(PGconn *conn)
{
    const char *create_query =
        "CREATE TABLE IF NOT EXISTS blockchain ("
        "block_id SERIAL PRIMARY KEY,"
        "previous_hash VARCHAR(64) NOT NULL,"
        "hash VARCHAR(64) NOT NULL UNIQUE,"
        "nonce INTEGER NOT NULL,"
        "timestamp TIMESTAMP NOT NULL,"
        "game_item_type INTEGER NOT NULL,"
        "game_item TEXT NOT NULL,"
        "created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP"
        ")";

    PGresult *res = PQexec(conn, create_query);
    if (PQresultStatus(res) != PGRES_COMMAND_OK)
    {
        fprintf(stderr, "Failed to create blockchain table: %s\n", PQerrorMessage(conn));
        PQclear(res);
        return 0;
    }
    PQclear(res);
    return 1;
}

// Sauvegarde un bloc dans la BDD - VERSION CORRIGÉE
int save_block_to_db(PGconn *conn, Block *block)
{
    char *query = NULL;
    char *escaped_game_item = NULL;
    int error = 0;

    // Allouer de l'espace pour la chaîne échappée (2x la taille originale + 1)
    escaped_game_item = malloc(strlen(block->gameItem) * 2 + 1);
    if (!escaped_game_item)
    {
        fprintf(stderr, "Failed to allocate memory for escaped string\n");
        return 0;
    }

    // Échapper les caractères spéciaux dans gameItem
    PQescapeStringConn(conn, escaped_game_item, block->gameItem, strlen(block->gameItem), &error);
    if (error)
    {
        fprintf(stderr, "Failed to escape string for block %d\n", block->Blockid);
        free(escaped_game_item);
        return 0;
    }

    // Calculer la taille nécessaire pour la requête
    size_t query_size = snprintf(NULL, 0,
                                 "INSERT INTO blockchain (previous_hash, hash, nonce, timestamp, game_item_type, game_item) "
                                 "VALUES ('%s', '%s', %d, to_timestamp(%ld), %d, '%s')",
                                 block->PreviousHash,
                                 block->hash,
                                 block->nonce,
                                 (long)block->timestamp,
                                 block->gameItemType,
                                 escaped_game_item) +
                        1;

    // Allouer l'espace nécessaire
    query = malloc(query_size);
    if (!query)
    {
        fprintf(stderr, "Failed to allocate memory for query\n");
        free(escaped_game_item);
        return 0;
    }

    // Construire la requête
    snprintf(query, query_size,
             "INSERT INTO blockchain (previous_hash, hash, nonce, timestamp, game_item_type, game_item) "
             "VALUES ('%s', '%s', %d, to_timestamp(%ld), %d, '%s')",
             block->PreviousHash,
             block->hash,
             block->nonce,
             (long)block->timestamp,
             block->gameItemType,
             escaped_game_item);

    PGresult *res = PQexec(conn, query);
    if (PQresultStatus(res) != PGRES_COMMAND_OK)
    {
        fprintf(stderr, "Failed to save block %d: %s\n", block->Blockid, PQerrorMessage(conn));
        free(escaped_game_item);
        free(query);
        PQclear(res);
        return 0;
    }

    PQclear(res);
    free(escaped_game_item);
    free(query);
    return 1;
}

// Charge la blockchain depuis la BDD
Blockchain *load_blockchain_from_db(PGconn *conn, int difficulty)
{
    const char *query =
        "SELECT block_id, previous_hash, hash, nonce, "
        "EXTRACT(EPOCH FROM timestamp) as ts, "
        "game_item_type, game_item "
        "FROM blockchain ORDER BY block_id ASC";

    PGresult *res = PQexec(conn, query);
    if (PQresultStatus(res) != PGRES_TUPLES_OK)
    {
        fprintf(stderr, "Failed to load blockchain: %s\n", PQerrorMessage(conn));
        PQclear(res);
        return NULL;
    }

    int num_rows = PQntuples(res);
    if (num_rows == 0)
    {
        PQclear(res);
        return NULL;
    }

    // Créer la structure blockchain
    Blockchain *blockchain = (Blockchain *)malloc(sizeof(Blockchain));
    if (!blockchain)
    {
        PQclear(res);
        return NULL;
    }

    blockchain->genesisBlock = NULL;
    blockchain->lastBlock = NULL;
    blockchain->length = 0;
    blockchain->difficulty = difficulty;

    Block *previous = NULL;

    for (int i = 0; i < num_rows; i++)
    {
        Block *block = (Block *)malloc(sizeof(Block));
        if (!block)
        {
            free_blockchain(blockchain);
            PQclear(res);
            return NULL;
        }

        block->Blockid = atoi(PQgetvalue(res, i, 0));
        strncpy(block->PreviousHash, PQgetvalue(res, i, 1), 64);
        block->PreviousHash[64] = '\0';
        strncpy(block->hash, PQgetvalue(res, i, 2), 64);
        block->hash[64] = '\0';
        block->nonce = atoi(PQgetvalue(res, i, 3));
        block->timestamp = (time_t)atol(PQgetvalue(res, i, 4));
        block->gameItemType = (GameItemType)atoi(PQgetvalue(res, i, 5));
        block->gameItem = strdup(PQgetvalue(res, i, 6));
        block->nextBlock = NULL;
        block->previousBlock = previous;

        // Lier les blocs
        if (previous)
        {
            previous->nextBlock = block;
        }
        else
        {
            blockchain->genesisBlock = block;
        }

        previous = block;
    }

    blockchain->lastBlock = previous;
    blockchain->length = num_rows;

    PQclear(res);
    return blockchain;
}

// Fonction pour créer ou charger une blockchain avec la BDD
Blockchain *create_blockchain_with_db(PGconn *conn, int difficulty)
{
    // Vérifier si la BDD est accessible
    if (PQstatus(conn) != CONNECTION_OK)
    {
        fprintf(stderr, "Database connection not available for blockchain\n");
        return NULL;
    }

    // Vérifier si une blockchain valide existe dans la BDD
    if (blockchain_exists(conn))
    {
        Blockchain *loaded = load_blockchain_from_db(conn, difficulty);
        if (loaded)
        {
            // Valider la chaîne chargée
            if (is_chain_valid(loaded))
            {
                printf("[BLOCKCHAIN] Blockchain loaded from database (hot start, %d blocks)\n", loaded->length);
                return loaded;
            }
            else
            {
                fprintf(stderr, "[BLOCKCHAIN] Loaded blockchain is invalid, creating new one\n");
                free_blockchain(loaded);
            }
        }
    }

    // Créer une nouvelle blockchain (cold start)
    printf("[BLOCKCHAIN] Creating new blockchain (cold start)\n");

    // Créer la table si nécessaire
    if (!create_blockchain_table(conn))
    {
        return NULL;
    }

    // Créer la blockchain en mémoire
    Blockchain *blockchain = create_blockchain(difficulty);
    if (!blockchain)
    {
        return NULL;
    }

    // Sauvegarder le genesis block
    if (!save_block_to_db(conn, blockchain->genesisBlock))
    {
        free_blockchain(blockchain);
        return NULL;
    }

    printf("[BLOCKCHAIN] New blockchain created with genesis block\n");
    return blockchain;
}
