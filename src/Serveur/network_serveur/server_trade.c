#include "server.h"
#include "../data/database.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netinet/in.h>

PendingTrade *pending_trades = NULL;
pthread_mutex_t trades_mutex = PTHREAD_MUTEX_INITIALIZER;

// Fonction pour vérifier la possession d'une carte

ClientInfo *find_client_by_player_id(int player_id)
{
    pthread_mutex_lock(&clients_list_mutex);
    ClientInfo *current = connected_clients;

    while (current)
    {
        if (current->player_id == player_id && current->is_authenticated)
        {
            pthread_mutex_unlock(&clients_list_mutex);
            return current;
        }
        current = current->next;
    }

    pthread_mutex_unlock(&clients_list_mutex);
    return NULL;
}

void handle_trade_request(ClientInfo *client, const char *json_data)
{
    if (!client->is_authenticated)
    {
        send_error(client->socket_fd, "Not authenticated");
        return;
    }

    printf("[TRADE] Demande reçue: %s\n", json_data);

    // Extraire les données du JSON
    int card_id = -1;
    int trader_id = -1;
    int trader_card_id = -1;

    // Extraire cardId
    if (!extract_int_from_json(json_data, "cardId", &card_id))
    {
        send_error(client->socket_fd, "Missing cardId");
        return;
    }

    // Extraire traderId
    char trader_id_str[20] = "";
    if (!extract_string_from_json(json_data, "traderId", trader_id_str, sizeof(trader_id_str)))
    {
        if (!extract_int_from_json(json_data, "traderId", &trader_id))
        {
            send_error(client->socket_fd, "Missing traderId");
            return;
        }
    }
    else
    {
        trader_id = atoi(trader_id_str);
    }

    // Extraire traderCardId
    if (!extract_int_from_json(json_data, "traderCardId", &trader_card_id))
    {
        send_error(client->socket_fd, "Missing traderCardId");
        return;
    }

    printf("[TRADE] Client %d veut échanger card %d contre card %d du joueur %d\n",
           client->player_id, card_id, trader_card_id, trader_id);

    // Vérifications de base
    if (card_id <= 0 || trader_id <= 0 || trader_card_id <= 0)
    {
        send_error(client->socket_fd, "Invalid parameters");
        return;
    }

    // Vérifier que le client possède sa carte
    PGconn *conn = db_connect();
    if (!conn)
    {
        send_error(client->socket_fd, "Database connection failed");
        return;
    }

    if (!verify_card_ownership(conn, card_id, client->player_id, "Client card ownership check failed"))
    {
        send_error(client->socket_fd, "You don't own this card");
        db_disconnect(conn);
        return;
    }

    if (!verify_card_ownership(conn, trader_card_id, trader_id, "Trader card ownership check failed"))
    {
        send_error(client->socket_fd, "Trader doesn't own the offered card");
        db_disconnect(conn);
        return;
    }

    pthread_mutex_lock(&clients_list_mutex);
    ClientInfo *target = NULL;
    ClientInfo *current = connected_clients;

    while (current)
    {
        if (current->player_id == trader_id && current->is_authenticated)
        {
            target = current;
            break;
        }
        current = current->next;
    }
    pthread_mutex_unlock(&clients_list_mutex);

    if (!target)
    {
        send_error(client->socket_fd, "Trader is not connected");
        db_disconnect(conn);
        return;
    }

    PendingTrade *trade = malloc(sizeof(PendingTrade));
    if (trade)
    {
        trade->from_player_id = client->player_id;
        trade->to_player_id = trader_id;
        trade->card_id = card_id;
        trade->trader_card_id = trader_card_id;
        trade->timestamp = time(NULL);

        pthread_mutex_lock(&trades_mutex);
        trade->next = pending_trades;
        pending_trades = trade;
        pthread_mutex_unlock(&trades_mutex);

        printf("[TRADE] Échange enregistré: %d -> %d (cartes: %d <-> %d)\n",
               client->player_id, trader_id, card_id, trader_card_id);
    }

    // Envoyer la demande au trader
    char request[BUFFER_SIZE];
    snprintf(request, sizeof(request),
             "{\"cmd\":\"TRADE_REQUEST\",\"data\":{"
             "\"fromPlayerId\":%d,"       // ID du demandeur
             "\"fromPlayerName\":\"%s\"," // Nom du demandeur
             "\"cardId\":%d,"             // Carte que le demandeur offre
             "\"traderCardId\":%d"        // Carte que le trader offre
             "}}\n",
             client->player_id,
             client->username,
             card_id,
             trader_card_id);

    printf("[TRADE] Envoi demande au trader %d (%s): %s",
           trader_id, target->username, request);

    char confirmation[BUFFER_SIZE];
    snprintf(confirmation, sizeof(confirmation),
             "{\"cmd\":\"TRADE_REQUEST\",\"data\":{"
             "\"fromPlayerId\":%d,"
             "\"fromPlayerName\":\"%s\","
             "\"traderId\":%d,"
             "\"traderName\":\"%s\","
             "\"cardId\":%d,"
             "\"traderCardId\":%d"
             "}}\n",
             client->player_id,
             client->username,
             trader_id,
             target->username,
             card_id,
             trader_card_id);

    printf("[TRADE] Envoi confirmation au demandeur: %s", confirmation);

    if (send(target->socket_fd, request, strlen(request), 0) < 0)
    {
        printf("[TRADE] Erreur envoi au trader\n");
        send_error(client->socket_fd, "Failed to send trade request");
        db_disconnect(conn);
        return;
    }

    send(client->socket_fd, confirmation, strlen(confirmation), 0);

    printf("[TRADE] Demande envoyée avec succès\n");
    db_disconnect(conn);
}

void handle_trade_response(ClientInfo *client, const char *json_data)
{
    int from_player_id, card_id, trader_card_id, accept;

    // Extraction manuelle
    if (!extract_int_from_json(json_data, "from_player", &from_player_id) ||
        !extract_int_from_json(json_data, "card_id", &card_id) ||
        !extract_int_from_json(json_data, "trader_card_id", &trader_card_id) ||
        !extract_int_from_json(json_data, "accept", &accept))
    {
        send_error(client->socket_fd, "Missing required fields in trade response");
        return;
    }

    // Trouver le demandeur
    ClientInfo *requester = find_client_by_player_id(from_player_id);
    if (!requester)
    {
        send_error(client->socket_fd, "Requesting player is no longer connected");
        return;
    }

    // Retirer l'échange de la liste des en attente
    pthread_mutex_lock(&trades_mutex);
    PendingTrade **ptr = &pending_trades;
    while (*ptr)
    {
        if ((*ptr)->from_player_id == from_player_id &&
            (*ptr)->to_player_id == client->player_id &&
            (*ptr)->card_id == card_id &&
            (*ptr)->trader_card_id == trader_card_id)
        {
            PendingTrade *to_remove = *ptr;
            *ptr = (*ptr)->next;
            free(to_remove);
            break;
        }
        ptr = &(*ptr)->next;
    }
    pthread_mutex_unlock(&trades_mutex);

    if (accept)
    {
        // Effectuer l'échange
        PGconn *conn = db_connect();
        if (!conn)
        {
            send_error(client->socket_fd, "Database connection failed");
            return;
        }

        // Exécuter l'échange dans la base de données
        if (!trade_card(conn, card_id, client->player_id) ||
            !trade_card(conn, trader_card_id, from_player_id))
        {
            send_error(client->socket_fd, "Trade failed in database");
            db_disconnect(conn);
            return;
        }

        // Enregistrer l'échange dans la blockchain
        pthread_mutex_lock(&blockchain_mutex);
        char game_item[512];
        snprintf(game_item, sizeof(game_item),
                 "{\"event\":\"TRADE\",\"from_player\":%d,\"to_player\":%d,"
                 "\"card1_id\":%d,\"card2_id\":%d}",
                 from_player_id, client->player_id, card_id, trader_card_id);
        add_block_to_chain(game_blockchain, card_trade_event, game_item, conn);
        pthread_mutex_unlock(&blockchain_mutex);

        db_disconnect(conn);

        // Notifier les deux joueurs
        char success_msg[256];
        snprintf(success_msg, sizeof(success_msg),
                 "{\"cmd\":\"TRADE_COMPLETE\",\"data\":{\"message\":\"Trade successful\"}}\n");
        send(client->socket_fd, success_msg, strlen(success_msg), 0);
        send(requester->socket_fd, success_msg, strlen(success_msg), 0);

        // Mettre à jour les informations pour tous les clients
        broadcast_player_info_to_all();
    }
    else
    {
        // Notifier le refus
        char decline_msg[256];
        snprintf(decline_msg, sizeof(decline_msg),
                 "{\"cmd\":\"TRADE_DECLINED\",\"data\":{\"by_player\":%d}}\n",
                 client->player_id);
        send(requester->socket_fd, decline_msg, strlen(decline_msg), 0);
    }
}

void process_trade_accept(ClientInfo *trader, ClientInfo *requester, int from_player_id, int card_id, int trader_card_id)
{
    printf("[TRADE] Trader %s (%d) accepte l'échange\n",
           trader->username, trader->player_id);

    // ENVOYER TRADE_ACCEPT AUX DEUX CLIENTS IMMÉDIATEMENT
    send_trade_accept_notification_both(requester, trader, card_id, trader_card_id);

    // Confirmer au trader que sa réponse a été reçue
    char response_sent[BUFFER_SIZE];
    snprintf(response_sent, sizeof(response_sent),
             "{\"cmd\":\"TRADE_RESPONSE_SENT\",\"data\":{"
             "\"message\":\"Your trade response has been received\"}}\n");
    send(trader->socket_fd, response_sent, strlen(response_sent), 0);

    // Échanger les cartes
    if (execute_trade_exchange(trader, requester, from_player_id, card_id, trader_card_id) == 1)
    {
        printf("[TRADE] Échange exécuté avec succès\n");
    }
    else
    {
        printf("[TRADE ERREUR] L'échange a échoué dans la base de données\n");
    }
}

void send_trade_accept_notification_both(ClientInfo *requester, ClientInfo *trader, int card_id, int trader_card_id)
{
    // Message pour le DEMANDEUR
    char accept_msg_requester[BUFFER_SIZE];
    snprintf(accept_msg_requester, sizeof(accept_msg_requester),
             "{\"cmd\":\"TRADE_ACCEPTED\",\"data\":{"
             "\"playerId\":%d,"      // ID du demandeur
             "\"traderId\":%d,"      // ID du trader
             "\"yourCardId\":%d,"    // Carte donnée par le demandeur
             "\"traderCardId\":%d,"  // Carte reçue du trader
             "\"traderName\":\"%s\"" // Nom du trader
             "}}\n",
             requester->player_id, // ID du demandeur
             trader->player_id,    // ID du trader
             card_id,              // Carte donnée par le demandeur
             trader_card_id,       // Carte reçue du trader
             trader->username);    // Nom du trader

    // Message pour le TRADER
    char accept_msg_trader[BUFFER_SIZE];
    snprintf(accept_msg_trader, sizeof(accept_msg_trader),
             "{\"cmd\":\"TRADE_ACCEPTED\",\"data\":{"
             "\"playerId\":%d,"      // ID du trader
             "\"traderId\":%d,"      // ID du demandeur
             "\"yourCardId\":%d,"    // Carte donnée par le trader
             "\"traderCardId\":%d,"  // Carte reçue du demandeur
             "\"traderName\":\"%s\"" // Nom du demandeur
             "}}\n",
             trader->player_id,
             requester->player_id,
             trader_card_id,
             card_id,
             requester->username);

    // Envoi au demandeur
    if (send(requester->socket_fd, accept_msg_requester, strlen(accept_msg_requester), 0) < 0)
    {
        printf("[TRADE ERREUR] Échec envoi TRADE_ACCEPTED au demandeur %s\n", requester->username);
    }
    else
    {
        printf("[TRADE] TRADE_ACCEPTED envoyé au demandeur %s\n", requester->username);
    }

    // Envoi au trader
    if (send(trader->socket_fd, accept_msg_trader, strlen(accept_msg_trader), 0) < 0)
    {
        printf("[TRADE ERREUR] Échec envoi TRADE_ACCEPTED au trader %s\n", trader->username);
    }
    else
    {
        printf("[TRADE] TRADE_ACCEPTED envoyé au trader %s\n", trader->username);
    }
}

// Fonction pour envoyer la notification d'acceptation
void send_trade_accept_notification(ClientInfo *requester, ClientInfo *trader, int from_player_id, int card_id, int trader_card_id)
{
    char accept_msg[BUFFER_SIZE];
    snprintf(accept_msg, sizeof(accept_msg),
             "{\"cmd\":\"TRADE_ACCEPTED\",\"data\":{"
             "\"playerId\":%d,"      // ID du demandeur
             "\"traderId\":%d,"      // ID du trader
             "\"yourCardId\":%d,"    // Carte donnée par le demandeur
             "\"traderCardId\":%d,"  // Carte reçue du trader
             "\"traderName\":\"%s\"" // Nom du trader
             "}}\n",
             from_player_id,    // ID du demandeur
             trader->player_id, // ID du trader
             card_id,           // Carte donnée par le demandeur
             trader_card_id,    // Carte reçue du trader
             trader->username); // Nom du trader

    if (send(requester->socket_fd, accept_msg, strlen(accept_msg), 0) < 0)
    {
        printf("[TRADE] Erreur envoi TRADE_ACCEPTED au demandeur\n");
    }
    else
    {
        printf("[TRADE] TRADE_ACCEPTED envoyé au demandeur\n");
    }
}
// Fonction pour exécuter l'échange dans la base de données
int execute_trade_exchange(ClientInfo *trader, ClientInfo *requester, int from_player_id, int card_id, int trader_card_id)
{
    printf("[TRADE] Tentative d'échange: card %d -> player %d, card %d -> player %d\n",
           card_id, trader->player_id, trader_card_id, from_player_id);

    PGconn *conn = db_connect();
    if (!conn)
    {
        send_error(trader->socket_fd, "Database connection failed");
        send_error(requester->socket_fd, "Database error during trade");
        return 0;
    }

    if (!verify_card_ownership(conn, card_id, from_player_id, "Requester card check failed"))
    {
        send_error(trader->socket_fd, "Requester no longer owns the card");
        send_error(requester->socket_fd, "You no longer own the card");
        db_disconnect(conn);
        return 0;
    }

    if (!verify_card_ownership(conn, trader_card_id, trader->player_id, "Trader card check failed"))
    {
        send_error(trader->socket_fd, "You no longer own the card");
        send_error(requester->socket_fd, "Trader no longer owns the card");
        db_disconnect(conn);
        return 0;
    }

    // Effectuer l'échange
    int success = 1;
    if (!trade_card(conn, card_id, trader->player_id))
    {
        success = 0;
        printf("[TRADE] Échec: trade_card(%d, %d)\n", card_id, trader->player_id);
    }

    if (success && !trade_card(conn, trader_card_id, from_player_id))
    {
        success = 0;
        printf("[TRADE] Échec: trade_card(%d, %d)\n", trader_card_id, from_player_id);
    }

    if (success)
    {
        // Envoyer les messages de complétion
        send_trade_complete_messages(trader, requester, card_id, trader_card_id);
        printf("[TRADE] Échange réussi\n");

        // Mettre à jour les listes
        broadcast_player_info_to_all();

        db_disconnect(conn);
        return 1;
    }
    else
    {
        send_error(trader->socket_fd, "Trade failed in database");
        send_error(requester->socket_fd, "Trade failed in database");
        db_disconnect(conn);
        return 0;
    }
}
// Nouvelle fonction avec gestion d'erreur
int verify_and_handle_card_ownership(PGconn *conn, int card_id, int expected_owner, ClientInfo *owner_client, ClientInfo *other_client, const char *error_msg)
{
    char query[256];
    snprintf(query, sizeof(query),
             "SELECT id_player FROM Card WHERE id_card = %d", card_id);

    PGresult *res = PQexec(conn, query);
    if (PQresultStatus(res) != PGRES_TUPLES_OK || PQntuples(res) == 0)
    {
        send_error(owner_client->socket_fd, error_msg);
        send_error(other_client->socket_fd, error_msg);
        PQclear(res);
        return 0;
    }

    int actual_owner = atoi(PQgetvalue(res, 0, 0));
    PQclear(res);

    if (actual_owner != expected_owner)
    {
        send_error(owner_client->socket_fd, error_msg);
        send_error(other_client->socket_fd, error_msg);
        return 0;
    }

    return 1;
}

// Fonction pour envoyer les messages de complétion d'échange
void send_trade_complete_messages(ClientInfo *trader, ClientInfo *requester, int card_id, int trader_card_id)
{
    char success_msg[BUFFER_SIZE];

    // Message pour le trader (format cohérent avec TRADE_ACCEPTED)
    snprintf(success_msg, sizeof(success_msg),
             "{\"cmd\":\"TRADE_COMPLETE\",\"data\":{"
             "\"message\":\"Trade completed successfully with %s\","
             "\"playerId\":%d,"      // ID du trader
             "\"traderId\":%d,"      // ID du demandeur
             "\"yourCardId\":%d,"    // Carte donnée par le trader
             "\"traderCardId\":%d,"  // Carte reçue du demandeur
             "\"traderName\":\"%s\"" // Nom du demandeur
             "}}\n",
             requester->username,  // Nom du demandeur
             trader->player_id,    // ID du trader
             requester->player_id, // ID du demandeur
             trader_card_id,       // Carte donnée par le trader
             card_id,              // Carte reçue du demandeur
             requester->username); // Nom du demandeur
    send(trader->socket_fd, success_msg, strlen(success_msg), 0);

    // Message pour le demandeur
    snprintf(success_msg, sizeof(success_msg),
             "{\"cmd\":\"TRADE_COMPLETE\",\"data\":{"
             "\"message\":\"Trade completed successfully with %s\","
             "\"playerId\":%d,"      // ID du demandeur
             "\"traderId\":%d,"      // ID du trader
             "\"yourCardId\":%d,"    // Carte donnée par le demandeur
             "\"traderCardId\":%d,"  // Carte reçue du trader
             "\"traderName\":\"%s\"" // Nom du trader
             "}}\n",
             trader->username,     // Nom du trader
             requester->player_id, // ID du demandeur
             trader->player_id,    // ID du trader
             card_id,              // Carte donnée par le demandeur
             trader_card_id,       // Carte reçue du trader
             trader->username);    // Nom du trader
    send(requester->socket_fd, success_msg, strlen(success_msg), 0);
}

// Fonction pour gérer le refus d'un échange
void process_trade_decline(ClientInfo *trader, ClientInfo *requester)
{
    printf("[TRADE] Échange refusé par %s\n", trader->username);

    // Message au demandeur
    char decline_msg[BUFFER_SIZE];
    snprintf(decline_msg, sizeof(decline_msg),
             "{\"cmd\":\"TRADE_DECLINED\",\"data\":{"
             "\"message\":\"Trade declined by %s\"}}\n",
             trader->username);
    send(requester->socket_fd, decline_msg, strlen(decline_msg), 0);

    // Confirmation au trader
    char response[BUFFER_SIZE];
    snprintf(response, sizeof(response),
             "{\"cmd\":\"TRADE_DECLINED\",\"data\":{"
             "\"message\":\"You declined the trade with %s\"}}\n",
             requester->username);
    send(trader->socket_fd, response, strlen(response), 0);
}

void handle_trade_card(ClientInfo *client, const char *json_data)
{
    if (!client->is_authenticated)
    {
        send_error(client->socket_fd, "Not authenticated");
        return;
    }

    // Extraire card_id et new_owner_id
    int card_id = -1, new_owner_id = -1;

    if (!extract_int_from_json(json_data, "card_id", &card_id))
    {
        extract_int_from_json(json_data, "cardId", &card_id);
    }

    if (!extract_int_from_json(json_data, "new_owner_id", &new_owner_id))
    {
        extract_int_from_json(json_data, "newOwnerId", &new_owner_id);
    }

    printf("[TRADE DIRECT] Client %d veut donner card %d au joueur %d\n",
           client->player_id, card_id, new_owner_id);

    if (card_id <= 0 || new_owner_id <= 0)
    {
        send_error(client->socket_fd, "Invalid parameters");
        return;
    }

    // Vérifier la propriété
    PGconn *conn = db_connect();
    if (!conn)
    {
        send_error(client->socket_fd, "Database connection failed");
        return;
    }

    // Vérifier que le client possède la carte
    char query[256];
    snprintf(query, sizeof(query),
             "SELECT id_player FROM Card WHERE id_card = %d", card_id);

    PGresult *res = PQexec(conn, query);
    if (PQresultStatus(res) != PGRES_TUPLES_OK || PQntuples(res) == 0)
    {
        send_error(client->socket_fd, "Card not found");
        PQclear(res);
        db_disconnect(conn);
        return;
    }

    int owner_id = atoi(PQgetvalue(res, 0, 0));
    PQclear(res);

    if (owner_id != client->player_id)
    {
        send_error(client->socket_fd, "You don't own this card");
        db_disconnect(conn);
        return;
    }

    // Trouver le nom du nouveau propriétaire si connecté
    pthread_mutex_lock(&clients_list_mutex);
    char new_owner_name[50] = "Unknown";
    ClientInfo *current = connected_clients;
    while (current)
    {
        if (current->player_id == new_owner_id && current->is_authenticated)
        {
            strncpy(new_owner_name, current->username, sizeof(new_owner_name) - 1);
            break;
        }
        current = current->next;
    }
    pthread_mutex_unlock(&clients_list_mutex);

    // Effectuer le transfert
    if (trade_card(conn, card_id, new_owner_id))
    {
        char response[BUFFER_SIZE];
        snprintf(response, sizeof(response),
                 "{\"cmd\":\"TRADE_COMPLETE\",\"data\":{"
                 "\"message\":\"Card transferred successfully to %s\","
                 "\"cardId\":%d,"
                 "\"newOwnerId\":%d,"
                 "\"newOwnerName\":\"%s\""
                 "}}\n",
                 new_owner_name, // Nom du nouveau propriétaire
                 card_id,
                 new_owner_id,
                 new_owner_name);

        send(client->socket_fd, response, strlen(response), 0);
        printf("[TRADE DIRECT] Transfert réussi\n");

        // Mettre à jour les listes
        broadcast_player_info_to_all();
    }
    else
    {
        send_error(client->socket_fd, "Transfer failed");
    }

    db_disconnect(conn);
}