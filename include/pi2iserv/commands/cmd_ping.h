/**
 * @file cmd_ping.h
 * @brief Handler de la commande MPP PING
 */
#ifndef PI2ISERV_COMMANDS_CMD_PING_H
#define PI2ISERV_COMMANDS_CMD_PING_H

#include <stdint.h>

#include "shared/inet/mpp.h"

/**
 * @brief Traite une requête PING
 * @param req Requête MPP reçue
 * @param resp Réponse MPP à remplir
 * @param authUserId Identifiant utilisateur authentifié
 * @param userData Contexte applicatif
 * @return Statut MPP de réponse
 */
mpp_status_t cmd_ping_handle(const mpp_request_t *req, mpp_response_t *resp, int64_t authUserId, void *userData);

#endif /* PI2ISERV_COMMANDS_CMD_PING_H */
