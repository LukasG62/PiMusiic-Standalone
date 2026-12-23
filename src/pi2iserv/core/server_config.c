#include "pi2iserv/core/server_config.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

void server_config_init_defaults(server_config_t *config) {
    if (!config) {
        return;
    }
    config->threadPoolSize = SERVER_CONFIG_DEFAULT_THREAD_POOL;
}

void server_config_app_parser(const char *key, const char *value, void *appConfig) {
    if (!key || !value || !appConfig) return;
    server_config_t *cfg = (server_config_t *)appConfig;

    if (strcmp(key, "thread_pool") == 0) {
        if (value[0] == '\0') return;
        char *endptr = NULL;
        long val = strtol(value, &endptr, 10);
        if (*endptr == '\0' && val > 0 && val <= INT_MAX) {
            cfg->threadPoolSize = (int)val;
        }
    }
}
