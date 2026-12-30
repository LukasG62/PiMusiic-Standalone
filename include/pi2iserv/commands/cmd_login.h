/**
 * @file cmd_login.h
 * @brief Handler de la commande MPP LOGIN
 */
#ifndef PI2ISERV_COMMANDS_CMD_LOGIN_H
#define PI2ISERV_COMMANDS_CMD_LOGIN_H

#include <stdint.h>

#include "shared/inet/mpp.h"

/**
 * @brief Traite une requête LOGIN, vérifie les identifiants et ouvre une session
 * @param req Requête MPP reçue
 * @param resp Réponse MPP
 * @param authUserId Identifiant utilisateur authentifié
 * @param userData Contexte transmis aux handlers de commandes MPP
 * @return Statut MPP de réponse
 */
mpp_status_t cmd_login_handle(const mpp_request_t *req, mpp_response_t *resp, int64_t authUserId, void *userData);

#endif /* PI2ISERV_COMMANDS_CMD_LOGIN_H */
