#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <errno.h>
#include <ctype.h>
#include <stdarg.h>

#include "shared/core/config.h"
#include "ini.h"

static __thread char s_last_error[512] = "";

/**
 * @brief Structure pour suivre les champs obligatoires et valides
 *      - server_ip : true si server_ip est présent et non vide
 *      - server_port : true si server_port est présent et valide
 *      - invalid_port : true si server_port est présent mais invalide
 *      - log_level : true si log_level est présent
 *      - log_file : true si log_file est présent
 */
typedef struct {
    bool server_ip;
    bool server_port;
    bool invalid_port;
    bool log_level;
    bool log_file;
} fields_tracker_t;

/**
 * @brief Structure pour réunir les informations nécessaires au parsing de configuration
 *      - common_config : pointeur vers la configuration commune
 *      - app_config : pointeur vers la configuration spécifique de l'application
 *      - app_parser : fonction de parsing spécifique pour les sections hors [Network] et [Logging]
 *      - tracker : structure pour suivre les champs obligatoires et valides 
 */
typedef struct {
    config_common_t* common_config;
    void* app_config;
    config_app_parser_fn_t app_parser;
    fields_tracker_t tracker;
} config_payload_t;

static void set_last_error(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vsnprintf(s_last_error, sizeof(s_last_error), fmt, args);
    va_end(args);
}

static int finalize_config(config_payload_t* payload, const char* source_name, int parse_result) {
    if (parse_result == -1) {
        set_last_error("Impossible d'ouvrir le fichier de configuration '%s': %s", 
                       source_name, strerror(errno));
        return CONFIG_ERR_FILE_NOT_FOUND;
    }
    if (parse_result > 0) {
        set_last_error("Erreur de syntaxe dans '%s' à la ligne %d", source_name, parse_result);
        return CONFIG_ERR_SYNTAX;
    }

    fields_tracker_t* t = &payload->tracker;

    if (t->invalid_port) {
        set_last_error("Paramètre 'server_port' invalide dans '%s' (doit être un entier entre 1 et 65535)", 
                       source_name);
        return CONFIG_ERR_INVALID_PORT;
    }

    if (!t->server_ip || payload->common_config->network.server_ip[0] == '\0') {
        set_last_error("Paramètre obligatoire 'server_ip' manquant ou vide dans [Network]");
        return CONFIG_ERR_MISSING_SERVER_IP;
    }

    if (!t->server_port) {
        set_last_error("Paramètre obligatoire 'server_port' manquant dans [Network]");
        return CONFIG_ERR_MISSING_SERVER_PORT;
    }

    set_last_error("Configuration '%s' analysée avec succès", source_name);
    return CONFIG_SUCCESS;
}

static int config_handler(void* user, const char* section, const char* name, const char* value) {
    if (!user || !section || !name || !value) {
        return 0;
    }

    config_payload_t* payload = (config_payload_t*)user;
    config_common_t* config = payload->common_config;

    #define MATCH(s, n) (strcasecmp(section, s) == 0 && strcasecmp(name, n) == 0)

    if (MATCH("Network", "server_ip")) {
        // Strip spaces
        while (*value && isspace((unsigned char)*value)) value++;
        if (*value == '\0') {
            payload->tracker.server_ip = false;
        } else {
            strncpy(config->network.server_ip, value, sizeof(config->network.server_ip) - 1);
            config->network.server_ip[sizeof(config->network.server_ip) - 1] = '\0';
            payload->tracker.server_ip = true;
        }
    } 
    else if (MATCH("Network", "server_port")) {
        char* endptr = NULL;
        long port = strtol(value, &endptr, 10);
        while (endptr && isspace((unsigned char)*endptr)) endptr++;
        if (endptr == value || *endptr != '\0' || port <= 0 || port > 65535) {
            payload->tracker.invalid_port = true;
            payload->tracker.server_port = false;
        } else {
            config->network.server_port = (uint16_t)port;
            payload->tracker.server_port = true;
        }
    } 
    else if (MATCH("Logging", "level") || MATCH("Logging", "log_level")) {
        strncpy(config->logging.level, value, sizeof(config->logging.level) - 1);
        config->logging.level[sizeof(config->logging.level) - 1] = '\0';
        payload->tracker.log_level = true;
    } 
    else if (MATCH("Logging", "file") || MATCH("Logging", "log_file") || MATCH("Logging", "file_path")) {
        strncpy(config->logging.file_path, value, sizeof(config->logging.file_path) - 1);
        config->logging.file_path[sizeof(config->logging.file_path) - 1] = '\0';
        payload->tracker.log_file = true;
    } 
    else if (strcasecmp(section, "Network") != 0 && strcasecmp(section, "Logging") != 0) {
        if (payload->app_parser && payload->app_config) {
            payload->app_parser(section, name, value, payload->app_config);
        }
    }

    #undef MATCH
    return 1;
}

/**
 * @brief Initialise les valeurs par défaut dans une structure de configuration commune.
 *        - logging.level = "INFO"
 *        - logging.file_path = "<app_name>.log"
 *        - network.server_ip = ""
 *        - network.server_port = 0
 * @param common Pointeur vers la structure commune à initialiser
 * @param app_name Nom optionnel de l'application (si NULL, déterminé automatiquement)
 */
void config_init_defaults(config_common_t* common, const char* app_name) {
    if (!common) {
        return;
    }
    memset(common, 0, sizeof(config_common_t));

    strncpy(common->logging.level, "INFO", sizeof(common->logging.level) - 1);
    common->logging.level[sizeof(common->logging.level) - 1] = '\0';

    const char* name = app_name;
    if (!name || name[0] == '\0') {
        name = "application";
    }
    snprintf(common->logging.file_path, sizeof(common->logging.file_path), "%s.log", name);
}

/**
 * @brief Convertit un code d'erreur de configuration en message descriptif
 * @param err Code d'erreur
 * @return Chaîne constante décrivant l'erreur
 */
const char* config_strerror(config_error_t err) {
    switch (err) {
        case CONFIG_SUCCESS:
            return "Configuration validée avec succès";
        case CONFIG_ERR_NULL_PARAM:
            return "Paramètre requis NULL";
        case CONFIG_ERR_FILE_NOT_FOUND:
            return "Fichier de configuration introuvable ou inaccessible";
        case CONFIG_ERR_SYNTAX:
            return "Erreur de syntaxe dans le fichier de configuration";
        case CONFIG_ERR_MISSING_SERVER_IP:
            return "Clé obligatoire 'server_ip' manquante ou vide dans la section [Network]";
        case CONFIG_ERR_MISSING_SERVER_PORT:
            return "Clé obligatoire 'server_port' manquante dans la section [Network]";
        case CONFIG_ERR_INVALID_PORT:
            return "Valeur de port réseau invalide dans [Network] (doit être comprise entre 1 et 65535)";
        case CONFIG_ERR_INVALID_LOG_LEVEL:
            return "Niveau de journalisation invalide dans la section [Logging]";
        default:
            return "Erreur de configuration inconnue";
    }
}

/**
 * @brief Retourne les détails textuels complets de la dernière erreur (fichier, ligne, cause)
 * @return Chaîne contenant le message d'erreur détaillé
 */
const char* config_get_last_error(void) {
    return s_last_error;
}

/**
 * @brief Journalise une erreur de configuration sur stderr
 * @param err Code d'erreur
 * @param context Contexte additionnel optionnel (ex: nom de fichier)
 */
void config_log_error(config_error_t err, const char* context) {
    if (err == CONFIG_SUCCESS) {
        return;
    }
    const char* last_msg = config_get_last_error();
    if (context && context[0] != '\0') {
        fprintf(stderr, "[CONFIG ERROR] [%s] %s: %s\n", context, config_strerror(err), last_msg);
    } else {
        fprintf(stderr, "[CONFIG ERROR] %s: %s\n", config_strerror(err), last_msg);
    }
}

/**
 * @brief Parse un fichier INI de configuration
 * @param filename Nom du fichier INI
 * @param common Pointeur vers la structure commune à remplir
 * @param app_config Pointeur vers la structure spécifique (peut être NULL)
 * @param parser Callback de parsing spécifique (peut être NULL)
 * @return CONFIG_SUCCESS (0) si succès, code d'erreur négatif sinon
 */
int config_parse_file(const char* filename, config_common_t* common, void* app_config, config_app_parser_fn_t parser) {
    if (!filename || !common) {
        set_last_error("Paramètre obligatoire NULL fourni à parse_config_file");
        return CONFIG_ERR_NULL_PARAM;
    }

    config_init_defaults(common, NULL);

    config_payload_t payload = {
        .common_config = common,
        .app_config = app_config,
        .app_parser = parser,
        .tracker = {0}
    };

    int result = ini_parse(filename, config_handler, &payload);
    return finalize_config(&payload, filename, result);
}

/**
 * @brief Parse une chaîne de caractères contenant une configuration au format INI
 * @param ini_string Contenu du fichier INI en mémoire
 * @param common Pointeur vers la structure commune à remplir
 * @param app_config Pointeur vers la structure spécifique (peut être NULL)
 * @param parser Callback de parsing spécifique (peut être NULL)
 * @return CONFIG_SUCCESS (0) si succès, code d'erreur négatif sinon
 */
int config_parse_string(const char* ini_string, config_common_t* common, void* app_config, config_app_parser_fn_t parser) {
    if (!ini_string || !common) {
        set_last_error("Paramètre obligatoire NULL fourni à parse_config_string");
        return CONFIG_ERR_NULL_PARAM;
    }

    config_init_defaults(common, NULL);

    config_payload_t payload = {
        .common_config = common,
        .app_config = app_config,
        .app_parser = parser,
        .tracker = {0}
    };

    int result = ini_parse_string(ini_string, config_handler, &payload);
    return finalize_config(&payload, "string_buffer", result);
}

bool config_parse_args(int argc, char *argv[], const char **outConfigPath) {
    if (outConfigPath) {
        *outConfigPath = NULL;
    }
    if (argc <= 1 || !argv || !outConfigPath) {
        return false;
    }

    const char *found = NULL;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (!arg) return false;

        const char *path = NULL;
        if (strcmp(arg, "-c") == 0 || strcmp(arg, "--config") == 0) {
            if (i + 1 >= argc) {
                return false;
            }
            path = argv[++i];
        } else if (strncmp(arg, "--config=", 9) == 0) {
            path = arg + 9;
        } else {
            return false;
        }

        if (!path || path[0] == '\0' || found != NULL) {
            return false;
        }
        found = path;
    }

    if (!found) {
        return false;
    }

    *outConfigPath = found;
    return true;
}
