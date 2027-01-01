/**
 * @file server_config.h
 * @brief Configuration spécifique du serveur Pi2iServ
 */
#ifndef PI2ISERV_CORE_SERVER_CONFIG_H
#define PI2ISERV_CORE_SERVER_CONFIG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "shared/core/config.h"

#define SERVER_CONFIG_DEFAULT_THREAD_POOL 4
#define SERVER_CONFIG_DEFAULT_DB_PATH "pi2iserv.db"
#define SERVER_CONFIG_DEFAULT_MIGRATIONS_DIR "sql/migrations"
#define SERVER_CONFIG_DEFAULT_AUTO_MIGRATE true
#define SERVER_CONFIG_DEFAULT_SESSION_TTL 3600U
#define SERVER_CONFIG_DEFAULT_MAX_SESSIONS_PER_USER 5U
#define SERVER_CONFIG_PATH_MAX 256U

/**
 * @brief Configuration de la section [Database] du serveur
 */
typedef struct {
    char path[SERVER_CONFIG_PATH_MAX]; /**< Chemin du fichier SQLite */
    char migrationsDir[SERVER_CONFIG_PATH_MAX]; /**< Répertoire des migrations SQL */
    bool autoMigrate; /**< Applique les migrations automatiquement au démarrage */
} server_db_config_t;

/**
 * @brief Configuration de la section [Session] du serveur
 */
typedef struct {
    uint32_t ttlSeconds; /**< Durée d'inactivité d'une session en secondes */
    size_t maxSessionsPerUser; /**< Nombre maximal de sessions simultanées par utilisateur */
} server_session_config_t;

/**
 * @brief Configuration des sections [Application], [Database] et [Session] du serveur
 */
typedef struct {
    int threadPoolSize; /**< Nombre de threads workers dans le pool */
    server_db_config_t database; /**< Configuration base de données */
    server_session_config_t session; /**< Configuration des sessions */
} server_config_t;

/**
 * @brief Initialise les valeurs par défaut de la configuration serveur
 * @param config Configuration à initialiser
 */
void server_config_init_defaults(server_config_t *config);

/**
 * @brief Callback de parsing INI pour les sections [Application], [Database] et [Session]
 * @param section Section INI courante
 * @param key Clé INI
 * @param value Valeur associée
 * @param appConfig Pointeur vers server_config_t
 */
void server_config_app_parser(const char *section, const char *key, const char *value, void *appConfig);

#endif /* PI2ISERV_CORE_SERVER_CONFIG_H */
