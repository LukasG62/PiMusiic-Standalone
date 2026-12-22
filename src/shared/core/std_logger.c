/**
 * @file std_logger.c
 * @brief Journalisation asynchrone sur la sortie standard
 */
#include "shared/core/std_logger.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

bool std_logger_init(logger_t *logger, log_level_t level) {
    if (!logger) {
        return false;
    }
    logger_init(logger, level, std_log_callback);
    return true;
}

void std_log_callback(log_level_t level, void *data) {
    if (!data) {
        return;
    }

    std_log_data_t *log_data = (std_log_data_t *)data;

    char dateStr[25];
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    strftime(dateStr, sizeof(dateStr), "%Y-%m-%d %H:%M:%S", t);

    fprintf(stdout, "[%s][%s][%s] %s: %s\n",
            dateStr,
            logger_level_to_string(level),
            log_data->module,
            log_data->func,
            log_data->message);
    fflush(stdout);

    free(log_data->message);
    free(log_data);
}

void std_log_send(log_level_t level, const char *module, const char *func, const char *format, ...) {
    logger_t *logger = &appLogger;

    if (!logger->loggerInitialized || level < logger->currentLogLevel || !format) {
        return;
    }

    std_log_data_t *data = malloc(sizeof(std_log_data_t));
    if (!data) {
        return;
    }

    data->module = module;
    data->func = func;

    va_list args, args_copy;
    va_start(args, format);
    va_copy(args_copy, args);

    int size_needed = vsnprintf(NULL, 0, format, args_copy);
    va_end(args_copy);
    if (size_needed < 0) {
        free(data);
        va_end(args);
        return;
    }

    data->message = malloc((size_t)size_needed + 1);
    if (!data->message) {
        free(data);
        va_end(args);
        return;
    }

    vsnprintf(data->message, (size_t)size_needed + 1, format, args);
    va_end(args);

    logger_log_async(logger, level, (void *)data);
}
