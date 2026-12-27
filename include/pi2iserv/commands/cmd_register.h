/**
 * @file cmd_register.h
 * @brief Handler de la commande MPP REGISTER
 */
#ifndef PI2ISERV_COMMANDS_CMD_REGISTER_H
#define PI2ISERV_COMMANDS_CMD_REGISTER_H

#include <stdint.h>

#include "shared/inet/mpp.h"

/**
 * @brief Traite une requête REGISTER et crée un compte utilisateur
 * @param req Requête MPP reçue
 * @param resp Réponse MPP à remplir
 * @param authUserId Identifiant utilisateur authentifié
 * @param userData Instance db_t du serveur
 * @return Statut MPP de réponse
 */
mpp_status_t cmd_register_handle(const mpp_request_t *req, mpp_response_t *resp, int64_t authUserId, void *userData);

#endif /* PI2ISERV_COMMANDS_CMD_REGISTER_H */
