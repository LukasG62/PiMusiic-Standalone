#ifndef PI2ISERV_CORE_SERVER_CONFIG_H
#define PI2ISERV_CORE_SERVER_CONFIG_H

#include "shared/core/config.h"

#define SERVER_CONFIG_DEFAULT_THREAD_POOL 4

/**
 * @brief Configuration de la section [Application] du serveur.
 */
typedef struct {
    int threadPoolSize; /**< Nombre de threads workers dans le pool. */
} server_config_t;

/**
 * @brief Initialise les valeurs par défaut de la configuration serveur.
 * @param config Configuration à initialiser.
 */
void server_config_init_defaults(server_config_t *config);

/**
 * @brief Callback de parsing INI pour la section [Application].
 * @param key Clé INI.
 * @param value Valeur associée.
 * @param appConfig Pointeur vers server_config_t.
 */
void server_config_app_parser(const char *key, const char *value, void *appConfig);

#endif
