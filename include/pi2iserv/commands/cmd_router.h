/**
 * @file cmd_router.h
 * @brief Routeur de commandes MPP 2.0 pour Pi2iServ
 */
#ifndef PI2ISERV_COMMANDS_CMD_ROUTER_H
#define PI2ISERV_COMMANDS_CMD_ROUTER_H

#include <stdbool.h>
#include <stdint.h>

#include "shared/inet/mpp.h"
#include "shared/inet/session.h"

#define CMD_ROUTER_TABLE_SIZE 256U

/** 
 * @brief Signature d'un handler de commande MPP 
 */
typedef mpp_status_t (*cmd_handler_fn)(const mpp_request_t *req, mpp_response_t *resp, int64_t authUserId, void *userData);

/** 
 * @brief Callback de validation du token d'authentification MPP
 */
typedef mpp_status_t (*cmd_auth_fn)(const uint8_t token[MPP_TOKEN_SIZE], bool refreshTtl, int64_t *outUserId, void *userData);

/** 
 * @brief Entrée de la table de routage MPP 
 */
typedef struct {
    bool requiresAuth; //!< Vrai si la commande nécessite un token d'authentification
    bool refreshTtl; //!< Vrai si le TTL du token doit être rafraîchi lors de l'authentification
    cmd_handler_fn handler; //!< Pointeur vers la fonction de traitement de la commande
} cmd_route_t;

/** 
 * @brief Configuration du routeur de commandes MPP 
 */
typedef struct {
    const cmd_route_t (*routes)[CMD_ROUTER_TABLE_SIZE]; //!< Table de routage indexée par mpp_opcode_t
    cmd_auth_fn authValidator; //!< Fonction de validation du token d'authentification
    void *appContext; //!< Contexte applicatif transmis aux callbacks
} cmd_router_t;

/**
 * @brief Initialise un routeur avec les routes par défaut du serveur
 * @param router Routeur à initialiser
 * @param authValidator Validateur de token
 * @param appContext Contexte applicatif transmis aux callbacks
 */
void cmd_router_init_default(cmd_router_t *router, cmd_auth_fn authValidator, void *appContext);

/**
 * @brief Valide un token de session MPP
 * @param token Token d'authentification reçu
 * @param refreshTtl true pour prolonger le TTL de la session
 * @param outUserId Identifiant utilisateur résolu en sortie
 * @param userData Contexte applicatif
 * @return MPP_STATUS_OK, MPP_STATUS_UNAUTHORIZED, MPP_STATUS_TOKEN_EXPIRED ou MPP_STATUS_INTERNAL_ERROR
 */
mpp_status_t cmd_router_auth_validate(const uint8_t token[MPP_TOKEN_SIZE], bool refreshTtl, int64_t *outUserId, void *userData);

/**
 * @brief Callback client pour worker_pool
 * @param client Session TCP cliente
 * @param userData Pointeur vers un cmd_router_t initialisé
 */
void cmd_router_handle_client(session_t *client, void *userData);

#endif /* PI2ISERV_COMMANDS_CMD_ROUTER_H */
