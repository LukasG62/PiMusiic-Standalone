/**
 * @file cmd_logout.h
 * @brief Handler de la commande MPP LOGOUT
 */
#ifndef PI2ISERV_COMMANDS_CMD_LOGOUT_H
#define PI2ISERV_COMMANDS_CMD_LOGOUT_H

#include <stdint.h>

#include "shared/inet/mpp.h"

/**
 * @brief Traite une requête LOGOUT et révoque le token de session courant
 * @param req Requête MPP reçue
 * @param resp Réponse MPP à remplir
 * @param authUserId Identifiant utilisateur authentifié
 * @param userData Contexte de commande
 * @return Statut MPP de réponse
 */
mpp_status_t cmd_logout_handle(const mpp_request_t *req, mpp_response_t *resp, int64_t authUserId, void *userData);

#endif /* PI2ISERV_COMMANDS_CMD_LOGOUT_H */
