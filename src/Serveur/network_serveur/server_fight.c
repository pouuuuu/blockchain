#include "server.h"
#include "../data/database.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <time.h>
#include <math.h>
#include <errno.h>

FightNode *active_fights = NULL;
pthread_mutex_t fights_mutex = PTHREAD_MUTEX_INITIALIZER;

// Calculer les dégâts
int calculate_damage(int attacker_ap, int defender_dp, int defender_hp)
{
    float damage = attacker_ap - (defender_dp * 0.5);
    return (damage < 1) ? 1 : (int)damage;
}

// Récupérer les stats d'une carte
int get_card_stats(PGconn *conn, int card_id, CardStats *stats)
{
    char query[256];
    snprintf(query, sizeof(query),
             "SELECT id_player, hp, max_hp, ap, dp FROM Card WHERE id_card = %d", card_id);

    PGresult *res = PQexec(conn, query);
    if (PQresultStatus(res) != PGRES_TUPLES_OK || PQntuples(res) == 0)
    {
        PQclear(res);
        return 0;
    }

    stats->card_id = card_id;
    stats->owner_id = atoi(PQgetvalue(res, 0, 0));
    stats->hp = atoi(PQgetvalue(res, 0, 1));
    stats->max_hp = atoi(PQgetvalue(res, 0, 2));
    stats->ap = atoi(PQgetvalue(res, 0, 3));
    stats->dp = atoi(PQgetvalue(res, 0, 4));

    PQclear(res);
    return 1;
}

// Ajouter un combat en attente
int add_pending_fight(int player1_id, int player2_id, int card1_id, int card2_id)
{
    FightNode *fight = malloc(sizeof(FightNode));
    if (!fight)
    {
        return 0;
    }

    fight->player1_id = player1_id;
    fight->player2_id = player2_id;
    fight->card1_id = card1_id;
    fight->card2_id = card2_id;
    fight->timestamp = time(NULL);

    pthread_mutex_lock(&fights_mutex);
    fight->next = active_fights;
    active_fights = fight;
    pthread_mutex_unlock(&fights_mutex);

    printf("[FIGHT] Combat enregistré: %d (card %d) vs %d (card %d)\n",
           player1_id, card1_id, player2_id, card2_id);

    return 1;
}

// Trouver et retirer un combat en attente
FightNode *find_and_remove_pending_fight(int player2_id)
{
    pthread_mutex_lock(&fights_mutex);
    FightNode *fight = NULL;
    FightNode *prev = NULL;
    FightNode *curr = active_fights;

    while (curr)
    {
        if (curr->player2_id == player2_id)
        {
            fight = curr;
            if (prev)
                prev->next = curr->next;
            else
                active_fights = curr->next;
            break;
        }
        prev = curr;
        curr = curr->next;
    }
    pthread_mutex_unlock(&fights_mutex);

    return fight;
}

// Vérifier la propriété d'une carte
int validate_card_ownership(PGconn *conn, int card_id, int expected_owner, CardStats *stats, const char *error_prefix)
{
    char query[256];
    snprintf(query, sizeof(query),
             "SELECT id_player, hp, ap, dp FROM Card WHERE id_card = %d", card_id);

    PGresult *res = PQexec(conn, query);
    if (PQresultStatus(res) != PGRES_TUPLES_OK || PQntuples(res) == 0)
    {
        PQclear(res);
        printf("[FIGHT] %s: carte non trouvée\n", error_prefix);
        return 0;
    }

    int owner_id = atoi(PQgetvalue(res, 0, 0));
    if (owner_id != expected_owner)
    {
        PQclear(res);
        printf("[FIGHT] %s: mauvais propriétaire (attendu: %d, trouvé: %d)\n",
               error_prefix, expected_owner, owner_id);
        return 0;
    }

    if (stats)
    {
        stats->card_id = card_id;
        stats->owner_id = owner_id;
        stats->hp = atoi(PQgetvalue(res, 0, 1));
        stats->ap = atoi(PQgetvalue(res, 0, 2));
        stats->dp = atoi(PQgetvalue(res, 0, 3));
    }

    PQclear(res);
    return 1;
}
// Envoyer demande de combat à l'adversaire
void send_fight_request(ClientInfo *opponent, ClientInfo *challenger, int card_id, CardStats *card_stats, int opponent_card_id, CardStats *opponent_card_stats)
{
    char request[BUFFER_SIZE];
    snprintf(request, sizeof(request),
             "{\"cmd\":\"FIGHT_REQUEST\",\"data\":{"
             "\"fromPlayerId\":%d,"
             "\"fromPlayerName\":\"%s\","
             "\"cardId\":%d,"
             "\"cardHp\":%d,"
             "\"cardAp\":%d,"
             "\"cardDp\":%d,"
             "\"opponentCardId\":%d,"
             "\"opponentCardHp\":%d,"
             "\"opponentCardAp\":%d,"
             "\"opponentCardDp\":%d"
             "}}\n",
             challenger->player_id,
             challenger->username,
             card_id, card_stats->hp, card_stats->ap, card_stats->dp,
             opponent_card_id, opponent_card_stats->hp,
             opponent_card_stats->ap, opponent_card_stats->dp);

    printf("[FIGHT] Envoi FIGHT_REQUEST à %d (%s)\n",
           opponent->player_id, opponent->username);

    if (send(opponent->socket_fd, request, strlen(request), 0) < 0)
    {
        printf("[FIGHT] Erreur envoi à l'adversaire\n");
    }
}

// Envoyer confirmation au demandeur
void send_fight_request_confirmation(ClientInfo *challenger, ClientInfo *opponent, int opponent_card_id)
{
    char confirmation[BUFFER_SIZE];
    snprintf(confirmation, sizeof(confirmation),
             "{\"cmd\":\"FIGHT_REQUEST\",\"data\":{"
             "\"opponentId\":%d,"
             "\"opponentName\":\"%s\","
             "\"opponentCardId\":%d"
             "}}\n",
             opponent->player_id,
             opponent->username,
             opponent_card_id);

    send(challenger->socket_fd, confirmation, strlen(confirmation), 0);
}

void send_fight_result_messages(ClientInfo *winner, ClientInfo *loser, int winner_card_id, int winner_card_hp, int loser_card_id)
{
    // Message FIGHT_RESULT pour le gagnant (changement de commande)
    char victory_msg[BUFFER_SIZE];
    snprintf(victory_msg, sizeof(victory_msg),
             "{\"cmd\":\"FIGHT_RESULT\",\"data\":{"
             "\"result\":\"victory\","
             "\"winnerPlayerId\":%d,"
             "\"winnerPlayerName\":\"%s\","
             "\"winnerCardId\":%d,"
             "\"winnerCardHp\":%d,"
             "\"loserPlayerId\":%d,"
             "\"loserPlayerName\":\"%s\","
             "\"loserCardId\":%d"
             "}}\n",
             winner->player_id,
             winner->username,
             winner_card_id,
             winner_card_hp,
             loser->player_id,
             loser->username,
             loser_card_id);

    // Message FIGHT_RESULT pour le perdant
    char defeat_msg[BUFFER_SIZE];
    snprintf(defeat_msg, sizeof(defeat_msg),
             "{\"cmd\":\"FIGHT_RESULT\",\"data\":{"
             "\"result\":\"defeat\","
             "\"winnerPlayerId\":%d,"
             "\"winnerPlayerName\":\"%s\","
             "\"winnerCardId\":%d,"
             "\"winnerCardHp\":%d,"
             "\"loserPlayerId\":%d,"
             "\"loserPlayerName\":\"%s\","
             "\"loserCardId\":%d"
             "}}\n",
             winner->player_id,
             winner->username,
             winner_card_id,
             winner_card_hp,
             loser->player_id,
             loser->username,
             loser_card_id);

    send(winner->socket_fd, victory_msg, strlen(victory_msg), 0);
    send(loser->socket_fd, defeat_msg, strlen(defeat_msg), 0);

    printf("[FIGHT] Résultats envoyés: %s (vainqueur) vs %s (perdant)\n",
           winner->username, loser->username);
}

void send_fight_draw_messages(ClientInfo *player1, ClientInfo *player2, int card1_id, int card2_id)
{
    char draw_msg[BUFFER_SIZE];

    snprintf(draw_msg, sizeof(draw_msg),
             "{\"cmd\":\"FIGHT_RESULT\",\"data\":{"
             "\"result\":\"draw\","
             "\"player1Id\":%d,"
             "\"player1Name\":\"%s\","
             "\"player1CardId\":%d,"
             "\"player2Id\":%d,"
             "\"player2Name\":\"%s\","
             "\"player2CardId\":%d"
             "}}\n",
             player1->player_id,
             player1->username,
             card1_id,
             player2->player_id,
             player2->username,
             card2_id);

    send(player1->socket_fd, draw_msg, strlen(draw_msg), 0);
    send(player2->socket_fd, draw_msg, strlen(draw_msg), 0);

    printf("[FIGHT] Résultat d'égalité envoyé à %s et %s\n",
           player1->username, player2->username);
}

// Envoyer message de refus
void send_fight_deny_messages(ClientInfo *decliner, ClientInfo *challenger)
{
    // Message FIGHT_DENY au demandeur
    char deny_msg[BUFFER_SIZE];
    snprintf(deny_msg, sizeof(deny_msg),
             "{\"cmd\":\"FIGHT_DENY\",\"data\":{"
             "\"message\":\"Fight declined by %s\","
             "\"opponentId\":%d,"
             "\"opponentName\":\"%s\""
             "}}\n",
             decliner->username,
             decliner->player_id,
             decliner->username);
    send(challenger->socket_fd, deny_msg, strlen(deny_msg), 0);

    // Confirmation FIGHT_DENY à celui qui refuse
    char response[BUFFER_SIZE];
    snprintf(response, sizeof(response),
             "{\"cmd\":\"FIGHT_DENY\",\"data\":{"
             "\"message\":\"You declined the fight\","
             "\"challengerId\":%d,"
             "\"challengerName\":\"%s\""
             "}}\n",
             challenger->player_id,
             challenger->username);
    send(decliner->socket_fd, response, strlen(response), 0);
}

// Simuler un round de combat
void simulate_fight_round(CardStats *attacker, CardStats *defender, int *defender_new_hp, int *damage_dealt)
{
    *damage_dealt = calculate_damage(attacker->ap, defender->dp, defender->hp);
    *defender_new_hp = defender->hp - *damage_dealt;
    if (*defender_new_hp < 0)
        *defender_new_hp = 0;
}

// Mettre à jour la base de données après combat
void update_database_after_fight(PGconn *conn, int winner_card_id, int winner_hp, int loser_player_id, int loser_card_id)
{
    // Supprimer la carte perdante
    Looser_delete_card(conn, loser_player_id, loser_card_id);

    // Mettre à jour les HP du gagnant
    char update_query[256];
    snprintf(update_query, sizeof(update_query),
             "UPDATE Card SET hp = %d WHERE id_card = %d",
             winner_hp, winner_card_id);
    PGresult *res = PQexec(conn, update_query);
    PQclear(res);
}

// Traiter l'issue du combat
void process_fight_outcome(PGconn *conn, ClientInfo *player1, ClientInfo *player2, CardStats *card1, CardStats *card2)
{
    if (card1->hp <= 0 && card2->hp <= 0)
    {
        // Égalité - supprimer les deux cartes
        printf("[FIGHT] Égalité! Les deux cartes sont détruites.\n");

        Looser_delete_card(conn, player1->player_id, card1->card_id);
        Looser_delete_card(conn, player2->player_id, card2->card_id);

        send_fight_draw_messages(player1, player2, card1->card_id, card2->card_id);
    }
    else if (card1->hp <= 0)
    {
        // Joueur 2 gagne
        printf("[FIGHT] Victoire de %s (carte %d)\n",
               player2->username, card2->card_id);

        update_database_after_fight(conn, card2->card_id, card2->hp,
                                    player1->player_id, card1->card_id);

        send_fight_result_messages(player2, player1,
                                   card2->card_id, card2->hp,
                                   card1->card_id);
    }
    else if (card2->hp <= 0)
    {
        // Joueur 1 gagne
        printf("[FIGHT] Victoire de %s (carte %d)\n",
               player1->username, card1->card_id);

        update_database_after_fight(conn, card1->card_id, card1->hp,
                                    player2->player_id, card2->card_id);

        send_fight_result_messages(player1, player2,
                                   card1->card_id, card1->hp,
                                   card2->card_id);
    }

    // Mettre à jour les listes des joueurs après le combat
    broadcast_player_info_to_all();
}
// Simuler le combat complet
void simulate_fight(CardStats *card1, CardStats *card2)
{
    int round = 1;
    int card1_new_hp, card2_new_hp;
    int damage_to_card1, damage_to_card2;

    // Boucle de combat simplifiée (pas de messages par round)
    while (card1->hp > 0 && card2->hp > 0)
    {
        // Carte 1 attaque carte 2
        simulate_fight_round(card1, card2, &card2_new_hp, &damage_to_card2);
        card2->hp = card2_new_hp;

        // Si carte 2 toujours en vie, elle attaque
        if (card2->hp > 0)
        {
            simulate_fight_round(card2, card1, &card1_new_hp, &damage_to_card1);
            card1->hp = card1_new_hp;
        }

        round++;
        if (round > 100) // Sécurité contre les boucles infinies
        {
            printf("[FIGHT] Combat trop long, arrêt forcé\n");
            card1->hp = 0;
            card2->hp = 0;
            break;
        }
    }
}

void handle_fight_request(ClientInfo *client, const char *json_data)
{
    if (!client->is_authenticated)
    {
        send_error(client->socket_fd, "Not authenticated");
        return;
    }

    // Extraire l'ID du client depuis le niveau racine
    int client_id = -1;
    if (!extract_int_from_json(json_data, "id", &client_id))
    {
        printf("[FIGHT WARN] Pas d'ID dans le JSON racine\n");
        // Continuer avec l'ID du client connecté
        client_id = client->player_id;
    }

    // Rechercher la section "data"
    const char *data_start = strstr(json_data, "\"data\":{");
    if (!data_start)
    {
        send_error(client->socket_fd, "Missing data field in JSON");
        return;
    }

    data_start += 8; // Pointer après "\"data\":{"

    // Extraire les paramètres depuis data
    int card_id = -1;
    int opponent_id = -1;
    int opponent_card_id = -1;

    if (!extract_int_from_json(data_start, "cardId", &card_id))
    {
        extract_int_from_json(data_start, "cardid", &card_id);
    }

    if (!extract_int_from_json(data_start, "opponentId", &opponent_id))
    {
        extract_int_from_json(data_start, "opponentid", &opponent_id);
    }

    if (!extract_int_from_json(data_start, "opponentCardId", &opponent_card_id))
    {
        extract_int_from_json(data_start, "opponentcardid", &opponent_card_id);
    }

    if (card_id <= 0)
    {
        send_error(client->socket_fd, "Invalid cardId parameter");
        return;
    }

    if (opponent_id <= 0)
    {
        send_error(client->socket_fd, "Invalid opponentId parameter");
        return;
    }

    if (opponent_card_id <= 0)
    {
        send_error(client->socket_fd, "Invalid opponentCardId parameter");
        return;
    }

    if (client->player_id == opponent_id)
    {
        send_error(client->socket_fd, "Cannot fight against yourself");
        return;
    }

    // Connexion à la base de données
    PGconn *conn = db_connect();
    if (!conn)
    {
        send_error(client->socket_fd, "Database connection failed");
        return;
    }

    // Vérifier la carte du client
    CardStats card_stats;
    if (!validate_card_ownership(conn, card_id, client->player_id, &card_stats, "Client"))
    {
        send_error(client->socket_fd, "You don't own this card or card not found");
        db_disconnect(conn);
        return;
    }

    // Vérifier la carte de l'adversaire
    CardStats opponent_card_stats;
    if (!validate_card_ownership(conn, opponent_card_id, opponent_id, &opponent_card_stats, "Opponent"))
    {
        send_error(client->socket_fd, "Opponent doesn't own the card");
        db_disconnect(conn);
        return;
    }

    // Vérifier si l'adversaire est connecté
    pthread_mutex_lock(&clients_list_mutex);
    ClientInfo *opponent = NULL;
    ClientInfo *current = connected_clients;

    while (current)
    {
        if (current->player_id == opponent_id && current->is_authenticated)
        {
            opponent = current;
            break;
        }
        current = current->next;
    }
    pthread_mutex_unlock(&clients_list_mutex);

    if (!opponent)
    {
        send_error(client->socket_fd, "Opponent is not connected");
        db_disconnect(conn);
        return;
    }

    // Enregistrer le combat en attente
    if (!add_pending_fight(client->player_id, opponent_id, card_id, opponent_card_id))
    {
        send_error(client->socket_fd, "Failed to register fight");
        db_disconnect(conn);
        return;
    }

    // Envoyer les messages FIGHT_REQUEST
    // Message à l'adversaire
    char request[BUFFER_SIZE];
    snprintf(request, sizeof(request),
             "{\"cmd\":\"FIGHT_REQUEST\",\"data\":{"
             "\"fromPlayerId\":%d,"
             "\"fromPlayerName\":\"%s\","
             "\"cardId\":%d,"
             "\"cardHp\":%d,"
             "\"cardAp\":%d,"
             "\"cardDp\":%d,"
             "\"opponentCardId\":%d"
             "}}\n",
             client->player_id,
             client->username,
             card_id, card_stats.hp, card_stats.ap, card_stats.dp,
             opponent_card_id);

    printf("[FIGHT] Envoi FIGHT_REQUEST à %d (%s)\n",
           opponent->player_id, opponent->username);

    if (send(opponent->socket_fd, request, strlen(request), 0) < 0)
    {
        printf("[FIGHT] Erreur envoi à l'adversaire\n");
    }

    // Message de confirmation au demandeur
    char confirmation[BUFFER_SIZE];
    snprintf(confirmation, sizeof(confirmation),
             "{\"cmd\":\"FIGHT_REQUEST_OK\",\"data\":{"
             "\"message\":\"Fight request sent to %s\","
             "\"opponentId\":%d,"
             "\"opponentName\":\"%s\","
             "\"opponentCardId\":%d"
             "}}\n",
             opponent->username,
             opponent->player_id,
             opponent->username,
             opponent_card_id);

    int bytes_sent = send(client->socket_fd, confirmation, strlen(confirmation), 0);
    if (bytes_sent < 0)
    {
        printf("[FIGHT ERROR] Échec envoi confirmation: %s\n", strerror(errno));
    }
    else
    {
        printf("[FIGHT] Confirmation envoyée (%d bytes) au client %d\n",
               bytes_sent, client->player_id);
    }
    printf("[FIGHT] Demande FIGHT_REQUEST envoyée avec succès\n");
    db_disconnect(conn);
}

// Gérer la réponse à un combat
void handle_fight_response(ClientInfo *client, const char *json_data)
{
    if (!client->is_authenticated)
    {
        send_error(client->socket_fd, "Not authenticated");
        return;
    }

    printf("[FIGHT] Réponse reçue de %s\n", client->username);

    // Déterminer si c'est ACCEPT ou DENY
    char cmd[50] = "";
    extract_string_from_json(json_data, "cmd", cmd, sizeof(cmd));

    int accepted = 0;
    if (strcmp(cmd, "FIGHT_ACCEPT") == 0)
    {
        accepted = 1;
        printf("[FIGHT] Réponse FIGHT_ACCEPT - Combat accepté!\n");
    }
    else if (strcmp(cmd, "FIGHT_DENY") == 0)
    {
        accepted = 0;
        printf("[FIGHT] Réponse FIGHT_DENY - Combat refusé\n");
    }
    else
    {
        send_error(client->socket_fd, "Invalid fight response command");
        return;
    }

    // Trouver le combat en attente
    FightNode *fight = find_and_remove_pending_fight(client->player_id);
    if (!fight)
    {
        send_error(client->socket_fd, "No pending fight found");
        return;
    }

    // Trouver le demandeur
    ClientInfo *challenger = find_client_by_player_id(fight->player1_id);
    if (!challenger)
    {
        free(fight);
        send_error(client->socket_fd, "Challenger is no longer connected");
        return;
    }

    if (accepted)
    {
        printf("[FIGHT] Début du combat %s vs %s\n",
               challenger->username, client->username);

        // Confirmation immédiate aux deux joueurs
        char accept_msg[BUFFER_SIZE];
        snprintf(accept_msg, sizeof(accept_msg),
                 "{\"cmd\":\"FIGHT_START\",\"data\":{"
                 "\"message\":\"Fight starting...\","
                 "\"opponentId\":%d,"
                 "\"opponentName\":\"%s\""
                 "}}\n",
                 client->player_id, client->username);
        send(challenger->socket_fd, accept_msg, strlen(accept_msg), 0);

        snprintf(accept_msg, sizeof(accept_msg),
                 "{\"cmd\":\"FIGHT_START\",\"data\":{"
                 "\"message\":\"Fight starting...\","
                 "\"opponentId\":%d,"
                 "\"opponentName\":\"%s\""
                 "}}\n",
                 challenger->player_id, challenger->username);
        send(client->socket_fd, accept_msg, strlen(accept_msg), 0);

        // Démarrer le combat
        start_fight(challenger, client, fight->card1_id, fight->card2_id);
    }
    else
    {
        printf("[FIGHT] Combat refusé\n");
        send_fight_deny_messages(client, challenger);
    }

    free(fight);
}

// Démarrer un combat après acceptation
void start_fight(ClientInfo *challenger, ClientInfo *opponent, int card1_id, int card2_id)
{
    printf("[FIGHT] Début du combat %s vs %s\n",
           challenger->username, opponent->username);

    PGconn *conn = db_connect();
    if (!conn)
    {
        send_error(challenger->socket_fd, "Database connection failed");
        send_error(opponent->socket_fd, "Database connection failed");
        return;
    }

    // Récupérer les stats initiales
    CardStats card1_stats, card2_stats;
    if (!get_card_stats(conn, card1_id, &card1_stats) ||
        !get_card_stats(conn, card2_id, &card2_stats))
    {
        send_error(challenger->socket_fd, "Failed to get card stats");
        send_error(opponent->socket_fd, "Failed to get card stats");
        db_disconnect(conn);
        return;
    }

    // Simuler le combat
    simulate_fight(&card1_stats, &card2_stats);

    // Traiter le résultat
    process_fight_outcome(conn, challenger, opponent, &card1_stats, &card2_stats);

    // Mettre à jour les listes
    broadcast_player_info_to_all();

    db_disconnect(conn);
}

// Gérer un combat direct (fonction de secours)
void handle_fight_card(ClientInfo *client, const char *json_data)
{
    if (!client->is_authenticated)
    {
        send_error(client->socket_fd, "Not authenticated");
        return;
    }

    printf("[FIGHT] Commande directe non implémentée\n");
    send_error(client->socket_fd, "Direct fights not implemented");
}

// Nettoyer les combats abandonnés
void cleanup_abandoned_fights()
{
    time_t now = time(NULL);

    pthread_mutex_lock(&fights_mutex);
    FightNode *prev = NULL;
    FightNode *curr = active_fights;

    while (curr)
    {
        if (now - curr->timestamp > 300) // 5 minutes
        {
            printf("[FIGHT] Nettoyage combat abandonné: %d vs %d\n",
                   curr->player1_id, curr->player2_id);

            FightNode *to_remove = curr;
            if (prev)
                prev->next = curr->next;
            else
                active_fights = curr->next;

            curr = curr->next;
            free(to_remove);
        }
        else
        {
            prev = curr;
            curr = curr->next;
        }
    }

    pthread_mutex_unlock(&fights_mutex);
}
