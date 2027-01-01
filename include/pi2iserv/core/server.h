#ifndef PI2ISERV_CORE_SERVER_H
#define PI2ISERV_CORE_SERVER_H

#include <stdbool.h>

#include "pi2iserv/core/server_config.h"
#include "pi2iserv/core/worker_pool.h"
#include "shared/core/config.h"
#include "shared/inet/session.h"

/**
 * @brief Codes d'erreur du cycle de vie serveur.
 */
typedef enum {
    SERVER_OK = 0, /**< Succès. */
    SERVER_ERR_INVALID_ARG = -1, /**< Paramètre invalide */
    SERVER_ERR_LISTEN = -2, /**< Échec d'ouverture de la socket d'écoute. */
    SERVER_ERR_POOL = -3 /**< Échec de démarrage du pool de workers. */
} server_err_t;

/**
 * @brief État complet d'une instance du serveur.
 */
typedef struct {
    session_t *listenSession; /**< session d'écoute. */
    worker_pool_t pool; /**< pool de threads workers. */
    volatile bool isRunning; /**< indique si le serveur est actif */
} server_t;

/**
 * @brief Retourne une description d'un code server_err_t.
 * @param err Code d'erreur serveur.
 * @return la description du code en question.
 */
const char *server_strerror(server_err_t err);

/**
 * @brief Ouvre la socket d'écoute et démarre le pool de workers.
 * @param server Instance à initialiser.
 * @param netConfig Configuration réseau.
 * @param srvConfig Configuration serveur.
 * @param handler Callback de traitement d'une session.
 * @param userData Contexte utilisateur.
 * @return SERVER_OK si succès, ou un code d'erreur négatif server_err_t.
 */
server_err_t server_init(server_t *server, const config_network_t *netConfig, const server_config_t *srvConfig, worker_client_handler_fn handler, void *userData);

/**
 * @brief Exécute la boucle des connexions entrantes.
 * @param server Serveur initialisé.
 */
void server_run(server_t *server);

/**
 * @brief Demande l'arrêt de la boucle d'acceptation.
 * @param server Serveur ciblé.
 */
void server_request_stop(server_t *server);

/**
 * @brief Arrête le pool de workers et détruit la session d'écoute.
 * @param server Serveur à détruire.
 */
void server_destroy(server_t *server);

#endif
