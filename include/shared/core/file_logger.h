/**
 * @file file_logger.h
 * @brief Journalisation asynchrone vers un fichier
 */
#ifndef SHARED_CORE_FILE_LOGGER_H
#define SHARED_CORE_FILE_LOGGER_H

#include "shared/core/logger.h"

extern logger_t appLogger;

#ifndef LOG_MOD_MAIN
#define LOG_MOD_LOGIC "LOGIC"
#define LOG_MOD_UI "UI"
#define LOG_MOD_INET "INET"
#define LOG_MOD_MAIN "MAIN"
#define LOG_MOD_WORKER "WORKER"
#endif


/**
 * @brief Payload transmis au callback du logger fichier.
 */
typedef struct {
    const char *module; /**< Nom du module émetteur. */
    const char *func; /**< Nom de la fonction émettrice. */
    char *message; /**< Message formaté alloué sur le tas. */
} file_log_data_t;

/**
 * @brief Initialise le logger fichier
 * @param logger Logger à initialiser
 * @param level Niveau de log minimal
 * @param path Chemin du fichier de log
 * @return true si succès, false sinon
 */
bool file_logger_init(logger_t *logger, log_level_t level, const char *path);

/**
 * @brief Callback de log qui écrit dans un fichier (sécurisé pour Ncurses)
 * @param level Niveau de log.
 * @param data Pointeur vers file_log_data_t.
 */
void file_log_callback(log_level_t level, void *data);

/**
 * @brief Fonction pour envoyer un message de log de manière asynchrone
 * @param level Niveau de log.
 * @param module Module emetteur.
 * @param func Fonction emettrice.
 * @param format Format du message.
 * @param ... arguments du message.
 */
void file_log_send(log_level_t level, const char *module, const char *func, const char *format, ...);

#ifndef LOG_DEBUG_ASYNC
#define LOG_DEBUG_ASYNC(module, format, ...) file_log_send(LOG_LEVEL_DEBUG, module, __func__, format, ##__VA_ARGS__)
#define LOG_INFO_ASYNC(module, format, ...) file_log_send(LOG_LEVEL_INFO, module, __func__, format, ##__VA_ARGS__)
#define LOG_WARNING_ASYNC(module, format, ...) file_log_send(LOG_LEVEL_WARNING, module, __func__, format, ##__VA_ARGS__)
#define LOG_ERROR_ASYNC(module, format, ...) file_log_send(LOG_LEVEL_ERROR, module, __func__, format, ##__VA_ARGS__)
#define LOG_FATAL_ASYNC(module, format, ...) file_log_send(LOG_LEVEL_FATAL, module, __func__, format, ##__VA_ARGS__)
#endif

#endif // SHARED_CORE_FILE_LOGGER_H
