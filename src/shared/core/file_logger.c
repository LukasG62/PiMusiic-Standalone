#include "shared/core/file_logger.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <time.h>

static char logFilePath[256] = "pimusiic.log";

bool file_logger_init(logger_t *logger, log_level_t level, const char *path) {
    if (!logger || !path || path[0] == '\0') {
        return false;
    }

    strncpy(logFilePath, path, sizeof(logFilePath) - 1);
    logFilePath[sizeof(logFilePath) - 1] = '\0';

    logger_init(logger, level, file_log_callback);
    return true;
}

void file_log_callback(log_level_t level, void *data) {
    if (!data) return;

    file_log_data_t *log_data = (file_log_data_t *)data;

    char dateStr[25];
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    strftime(dateStr, sizeof(dateStr), "%Y-%m-%d %H:%M:%S", t);

    FILE *logFile = fopen(logFilePath, "a");
    if (logFile) {
        fprintf(logFile, "[%s][%s][%s] %s: %s\n", 
                dateStr, 
                logger_level_to_string(level), 
                log_data->module, 
                log_data->func, 
                log_data->message);
        fclose(logFile);
    }

    free(log_data->message);
    free(log_data);
}

void file_log_send(log_level_t level, const char *module, const char *func, const char *format, ...) {
    logger_t *logger = &appLogger;

    if (!logger->loggerInitialized || level < logger->currentLogLevel || !format) {
        return;
    }

    file_log_data_t *data = malloc(sizeof(file_log_data_t));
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
