#include "pi2iserv/core/server_config.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/**
 * @brief Copie une chaîne bornée après suppression des espaces de tête
 * @param dst Buffer destination
 * @param dstSize Capacité du buffer destination
 * @param value Chaîne source
 */
static void copy_trimmed_string(char *dst, size_t dstSize, const char *value) {
    while (*value && isspace((unsigned char)*value)) value++;
    if (*value == '\0') return;

    strncpy(dst, value, dstSize - 1);
    dst[dstSize - 1] = '\0';
}

/**
 * @brief Parse un booléen INI (true/1/yes ou false/0/no)
 * @param value Chaîne source
 * @param outVal Valeur booléenne parsée
 * @return true si la valeur est reconnue, false sinon
 */
static bool parse_bool_value(const char *value, bool *outVal) {
    while (*value && isspace((unsigned char)*value)) value++;

    if (strcasecmp(value, "true") == 0 || strcmp(value, "1") == 0 || strcasecmp(value, "yes") == 0) {
        *outVal = true;
        return true;
    }
    if (strcasecmp(value, "false") == 0 || strcmp(value, "0") == 0 || strcasecmp(value, "no") == 0) {
        *outVal = false;
        return true;
    }
    return false;
}

/**
 * @brief Parse un entier non signé strictement positif borné par maxVal
 * @param value Chaîne source
 * @param maxVal Borne supérieure autorisée
 * @param outVal Valeur parsée en sortie
 * @return true si valide, false sinon
 */
static bool parse_positive_u64(const char *value, uint64_t maxVal, uint64_t *outVal) {
    while (*value && isspace((unsigned char)*value)) value++;
    if (!isdigit((unsigned char)*value)) return false;

    errno = 0;
    char *endptr = NULL;
    unsigned long long parsed = strtoull(value, &endptr, 10);
    if (errno != 0 || endptr == value || *endptr != '\0') return false;
    if (parsed == 0ULL || parsed > (unsigned long long)maxVal) return false;

    *outVal = (uint64_t)parsed;
    return true;
}

void server_config_init_defaults(server_config_t *config) {
    if (!config) return;

    config->threadPoolSize = SERVER_CONFIG_DEFAULT_THREAD_POOL;

    strncpy(config->database.path, SERVER_CONFIG_DEFAULT_DB_PATH, sizeof(config->database.path) - 1);
    config->database.path[sizeof(config->database.path) - 1] = '\0';

    strncpy(config->database.migrationsDir, SERVER_CONFIG_DEFAULT_MIGRATIONS_DIR, sizeof(config->database.migrationsDir) - 1);
    config->database.migrationsDir[sizeof(config->database.migrationsDir) - 1] = '\0';

    config->database.autoMigrate = SERVER_CONFIG_DEFAULT_AUTO_MIGRATE;
    config->session.ttlSeconds = SERVER_CONFIG_DEFAULT_SESSION_TTL;
    config->session.maxSessionsPerUser = SERVER_CONFIG_DEFAULT_MAX_SESSIONS_PER_USER;
}

void server_config_app_parser(const char *section, const char *key, const char *value, void *appConfig) {
    if (!section || !key || !value || !appConfig) return;
    server_config_t *cfg = (server_config_t *)appConfig;

    if (strcasecmp(section, "Application") == 0 || strcasecmp(section, "App") == 0) {
        if (strcasecmp(key, "thread_pool") == 0) {
            if (value[0] == '\0') return;
            errno = 0;
            char *endptr = NULL;
            long val = strtol(value, &endptr, 10);
            if (errno == 0 && endptr != value && *endptr == '\0' && val > 0 && val <= INT_MAX) {
                cfg->threadPoolSize = (int)val;
            }
        }
    } else if (strcasecmp(section, "Database") == 0) {
        if (strcasecmp(key, "path") == 0) {
            copy_trimmed_string(cfg->database.path, sizeof(cfg->database.path), value);
        } else if (strcasecmp(key, "migrations_dir") == 0) {
            copy_trimmed_string(cfg->database.migrationsDir, sizeof(cfg->database.migrationsDir), value);
        } else if (strcasecmp(key, "auto_migrate") == 0) {
            bool parsed = false;
            if (parse_bool_value(value, &parsed)) {
                cfg->database.autoMigrate = parsed;
            }
        }
    } else if (strcasecmp(section, "Session") == 0) {
        if (strcasecmp(key, "ttl") == 0) {
            uint64_t parsed = 0;
            if (parse_positive_u64(value, UINT32_MAX, &parsed)) {
                cfg->session.ttlSeconds = (uint32_t)parsed;
            }
        } else if (strcasecmp(key, "max_sessions_per_user") == 0) {
            uint64_t parsed = 0;
            if (parse_positive_u64(value, (uint64_t)SIZE_MAX, &parsed)) {
                cfg->session.maxSessionsPerUser = (size_t)parsed;
            }
        }
    }
}
