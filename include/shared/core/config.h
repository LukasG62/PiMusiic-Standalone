/**
 * @file config.h
 * @brief Module générique de lecture des fichiers de configuration INI.
 * 
 * Sections gérées en standard :
 * - [Network] : Configuration réseau
 * - [Logging] : Configuration de la journalisation
 * - Autres sections : Déléguées au callback applicatif
 */
#ifndef SHARED_CORE_CONFIG_H
#define SHARED_CORE_CONFIG_H

#include <stdint.h>
#include <stdbool.h>

/**
 * @enum config_error_t
 * @brief Codes d'erreur détaillés pour le parsing de configuration
 */
typedef enum {
    CONFIG_SUCCESS = 0, /**< Succès */
    CONFIG_ERR_NULL_PARAM = -1, /**< Paramètre obligatoire NULL */
    CONFIG_ERR_FILE_NOT_FOUND = -2, /**< Fichier introuvable ou inaccessible */
    CONFIG_ERR_SYNTAX = -3, /**< Erreur de syntaxe dans le fichier INI */
    CONFIG_ERR_MISSING_SERVER_IP = -4, /**< Paramètre obligatoire server_ip manquant dans [Network] */
    CONFIG_ERR_MISSING_SERVER_PORT = -5, /**< Paramètre obligatoire server_port manquant dans [Network] */
    CONFIG_ERR_INVALID_PORT = -6, /**< Port réseau invalide */
    CONFIG_ERR_INVALID_LOG_LEVEL = -7 /**< Niveau de log invalide */
} config_error_t;

/**
 * @brief Structure de configuration réseau
 */
typedef struct {
    char server_ip[64]; // Peut contenir une IP ou un hostname
    uint16_t server_port; // Port réseau
} config_network_t;

/**
 * @brief Structure de configuration de la journalisation
 */
typedef struct {
    char level[32]; // Niveau de journalisation
    char file_path[256]; // Chemin vers le fichier de sortie des logs
} config_logging_t;

/**
 * @brief Configuration commune de base
 */
typedef struct {
    config_network_t network;
    config_logging_t logging;
} config_common_t;

/**
 * @brief Callback de parsing des sections applicatives personnalisées
 * @param section Nom de la section INI
 * @param key Nom du paramètre
 * @param value Valeur du paramètre
 * @param app_config Pointeur vers la structure spécifique du composant
 */
typedef void (*config_app_parser_fn_t)(const char *section, const char *key, const char *value, void *app_config);

/**
 * @brief Initialise les valeurs par défaut dans une structure de configuration commune.
 *  - logging.level = "INFO"
 *  - logging.file_path = "<app_name>.log"
 *  - network.server_ip = ""
 *  - network.server_port = 0
 * @param common Pointeur vers la structure commune à initialiser
 * @param app_name Nom optionnel de l'application
 */
void config_init_defaults(config_common_t* common, const char* app_name);

/**
 * @brief Convertit un code d'erreur de configuration en message
 * @param err Code d'erreur
 * @return Chaîne constante décrivant l'erreur
 */
const char* config_strerror(config_error_t err);

/**
 * @brief Retourne les détails textuels complets de la dernière erreur
 * @return Chaîne contenant le message d'erreur détaillé
 */
const char* config_get_last_error(void);

/**
 * @brief Journalise une erreur de configuration sur stderr
 * @param err Code d'erreur
 * @param context Contexte additionnel optionnel
 */
void config_log_error(config_error_t err, const char* context);

/**
 * @brief Parse un fichier INI de configuration
 * @param filename Nom du fichier INI
 * @param common Pointeur vers la structure commune à remplir
 * @param app_config Pointeur vers la structure spécifique
 * @param parser Callback de parsing spécifique
 * @return CONFIG_SUCCESS si succès, code d'erreur négatif sinon
 */
int config_parse_file(const char* filename, config_common_t* common, void* app_config, config_app_parser_fn_t parser);

/**
 * @brief Parse une chaîne de caractères contenant une configuration au format INI
 * @param ini_string Contenu du fichier INI en mémoire
 * @param common Pointeur vers la structure commune à remplir
 * @param app_config Pointeur vers la structure spécifique
 * @param parser Callback de parsing spécifique
 * @return CONFIG_SUCCESS si succès, code d'erreur négatif sinon
 */
int config_parse_string(const char* ini_string, config_common_t* common, void* app_config, config_app_parser_fn_t parser);

/**
 * @brief Récupère le chemin du fichier de configuration passé avec -c ou --config.
 * @param argc Nombre d'arguments.
 * @param argv Tableau d'arguments.
 * @param outConfigPath Pointeur de sortie recevant le chemin (emprunté à argv).
 * @return true si un chemin unique et non vide est fourni, false sinon.
 */
bool config_parse_args(int argc, char *argv[], const char **outConfigPath);

#endif // SHARED_CORE_CONFIG_H
