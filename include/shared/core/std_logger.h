/**
 * @file std_logger.h
 * @brief Journalisation asynchrone sur la sortie standard
 */
#ifndef SHARED_CORE_STD_LOGGER_H
#define SHARED_CORE_STD_LOGGER_H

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
 * @brief Payload transmis au callback du logger stdout
 */
typedef struct {
    const char *module; /**< Nom du module émetteur */
    const char *func; /**< Nom de la fonction émettrice */
    char *message; /**< Message formaté */
} std_log_data_t;

/**
 * @brief Initialise le logger sur la sortie standard.
 * @param logger Logger à initialiser.
 * @param level Niveau de log minimal.
 * @return true si succès, false si logger est NULL.
 */
bool std_logger_init(logger_t *logger, log_level_t level);

/**
 * @brief Callback de log écrivant sur stdout
 * @param level Niveau de log
 * @param data Pointeur vers std_log_data_t
 */
void std_log_callback(log_level_t level, void *data);

/**
 * @brief Formate et envoie un message de log de manière asynchrone au std_logger
 * @param level Niveau de log
 * @param module Module émetteur
 * @param func Fonction émettrice
 * @param format Chaîne de format printf
 */
void std_log_send(log_level_t level, const char *module, const char *func, const char *format, ...);

#ifndef LOG_DEBUG_ASYNC
#define LOG_DEBUG_ASYNC(module, format, ...) std_log_send(LOG_LEVEL_DEBUG, module, __func__, format, ##__VA_ARGS__)
#define LOG_INFO_ASYNC(module, format, ...) std_log_send(LOG_LEVEL_INFO, module, __func__, format, ##__VA_ARGS__)
#define LOG_WARNING_ASYNC(module, format, ...) std_log_send(LOG_LEVEL_WARNING, module, __func__, format, ##__VA_ARGS__)
#define LOG_ERROR_ASYNC(module, format, ...) std_log_send(LOG_LEVEL_ERROR, module, __func__, format, ##__VA_ARGS__)
#define LOG_FATAL_ASYNC(module, format, ...) std_log_send(LOG_LEVEL_FATAL, module, __func__, format, ##__VA_ARGS__)
#endif

#endif // SHARED_CORE_STD_LOGGER_H
