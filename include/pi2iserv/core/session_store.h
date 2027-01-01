/**
 * @file session_store.h
 * @brief Store de sessions authentifiées en mémoire pour Pi2iServ
 */
#ifndef PI2ISERV_CORE_SESSION_STORE_H
#define PI2ISERV_CORE_SESSION_STORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "shared/inet/mpp.h"

/**
 * @brief Codes d'erreur du store de sessions
 */
typedef enum {
    SESSION_STORE_OK = 0, /**< Succès */
    SESSION_STORE_ERR_INVALID_ARG = -1, /**< Paramètre invalide */
    SESSION_STORE_ERR_ALLOC = -2, /**< Échec d'allocation mémoire */
    SESSION_STORE_ERR_INTERNAL = -3, /**< Erreur interne du store ou de libsodium */
    SESSION_STORE_ERR_NOT_FOUND = -4, /**< Token introuvable */
    SESSION_STORE_ERR_EXPIRED = -5 /**< Session expirée et purgée */
} session_store_err_t;

/**
 * @brief Fonction clock en millisecondes
 */
typedef uint64_t (*session_store_clock_fn)(void *userData);

/**
 * @brief Store de sessions authentifiées
 */
typedef struct __session_store_t session_store_t;

/**
 * @brief Convertit un code d'erreur en message
 * @param err Code d'erreur
 * @return Message décrivant l'erreur
 */
const char *session_store_strerror(session_store_err_t err);

/**
 * @brief Alloue et initialise un store de sessions
 * @param ttlSeconds Durée d'inactivité d'une session en secondes
 * @param maxSessionsPerUser Nombre maximal de sessions simultanées par utilisateur
 * @param outStore Pointeur recevant le store créé
 * @return SESSION_STORE_OK en cas de succès, ou un code d'erreur négatif
 */
session_store_err_t session_store_create(uint32_t ttlSeconds, size_t maxSessionsPerUser, session_store_t **outStore);

/**
 * @brief Efface et libère le store ainsi que toutes ses sessions
 * @param store Store à détruire
 */
void session_store_destroy(session_store_t *store);

/**
 * @brief Configure une fonction d'horloge personnalisée pour le store
 * @param store Store cible
 * @param clockFn Fonction d'horloge en millisecondes
 * @param clockCtx Contexte transmis à clockFn
 * @note Si clockFn est NULL, le store utilisera l'horloge système par défaut
 */
void session_store_set_clock(session_store_t *store, session_store_clock_fn clockFn, void *clockCtx);

/**
 * @brief Émet un nouveau token de session pour un utilisateur
 * @param store Store de sessions
 * @param userId Identifiant utilisateur
 * @param outToken Buffer recevant le token généré
 * @param outTtlSeconds Durée TTL en secondes en sortie
 * @return SESSION_STORE_OK en cas de succès, ou un code d'erreur négatif
 */
session_store_err_t session_store_issue(session_store_t *store, int64_t userId, uint8_t outToken[MPP_TOKEN_SIZE], uint32_t *outTtlSeconds);

/**
 * @brief Valide un token de session et rafraîchit éventuellement son TTL
 * @param store Store de sessions
 * @param token Token à vérifier
 * @param refreshTtl true pour prolonger le TTL en cas de succès
 * @param outUserId Identifiant utilisateur associé en sortie
 * @return SESSION_STORE_OK, SESSION_STORE_ERR_NOT_FOUND, SESSION_STORE_ERR_EXPIRED ou erreur
 */
session_store_err_t session_store_validate(session_store_t *store, const uint8_t token[MPP_TOKEN_SIZE], bool refreshTtl, int64_t *outUserId);

/**
 * @brief Révoque immédiatement un token de session
 * @param store Store de sessions
 * @param token Token à révoquer
 * @return SESSION_STORE_OK si révoqué, SESSION_STORE_ERR_NOT_FOUND si absent, ou erreur
 */
session_store_err_t session_store_revoke(session_store_t *store, const uint8_t token[MPP_TOKEN_SIZE]);

/**
 * @brief Retourne le nombre d'entrées actuellement stockées dans la table
 * @param store Store de sessions
 * @return Nombre d'entrées présentes
 */
size_t session_store_count(session_store_t *store);

#endif /* PI2ISERV_CORE_SESSION_STORE_H */
