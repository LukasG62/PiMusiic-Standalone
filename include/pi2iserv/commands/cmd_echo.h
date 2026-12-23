#ifndef PI2ISERV_COMMANDS_CMD_ECHO_H
#define PI2ISERV_COMMANDS_CMD_ECHO_H

#include "shared/inet/session.h"

#define CMD_ECHO_BUFFER_SIZE 4096U

/**
 * @brief Lit une requête unique sur la session et renvoie l'écho exact.
 * @param client Session TCP cliente active.
 * @param userData Contexte utilisateur inutilisé.
 * @note commande de test pour vérifier le rework de la couche réseau et du pool de threads.
 */
void cmd_echo_handle_client(session_t *client, void *userData);

#endif
