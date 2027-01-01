/**
 * @file db_user.h
 * @brief Repository SQLite de la table users
 */
#ifndef PI2ISERV_DB_USER_H
#define PI2ISERV_DB_USER_H

#include <stdint.h>

#include "pi2iserv/db/db_core.h"

#define DB_USER_USERNAME_MAX 255U
#define DB_USER_PASSWORD_MAX 255U
#define DB_USER_DATETIME_MAX 31U

/**
 * @brief Enregistrement utilisateur issu de la table users
 */
typedef struct {
    int64_t id; /**< Identifiant unique auto-incrémenté */
    char username[DB_USER_USERNAME_MAX + 1]; /**< Nom d'utilisateur */
    char password[DB_USER_PASSWORD_MAX + 1]; /**< Hash du mot de passe */
    char createdAt[DB_USER_DATETIME_MAX + 1]; /**< Date UTC de création (YYYY-MM-DD HH:MM:SS) */
} db_user_t;

/**
 * @brief Insère un nouvel utilisateur en base
 * @param db Handle de base de données ouvert
 * @param username Nom d'utilisateur non vide
 * @param password Hash du mot de passe non vide
 * @param outUserId Identifiant inséré (optionnel)
 * @return DB_OK si créé, DB_ERR_CONFLICT si username déjà pris, ou autre erreur
 */
db_err_t db_user_create(db_t *db, const char *username, const char *password, int64_t *outUserId);

/**
 * @brief Recherche un utilisateur par son nom d'utilisateur
 * @param db Handle de base de données ouvert
 * @param username Nom d'utilisateur recherché
 * @param outUser Structure remplie en cas de succès
 * @return DB_OK si trouvé, DB_ERR_NOT_FOUND si absent, ou autre erreur
 */
db_err_t db_user_find_by_username(db_t *db, const char *username, db_user_t *outUser);

#endif /* PI2ISERV_DB_USER_H */
