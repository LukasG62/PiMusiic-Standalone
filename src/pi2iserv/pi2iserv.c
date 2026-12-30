/**
 * @file pi2iserv.c
 * @brief Serveur de musique MPP
 * @version 2.0
 * @author Lukas Grando
 */

#include <signal.h>
#include <sodium.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shared/core/config.h"
#include "shared/core/std_logger.h"
#include "pi2iserv/core/server.h"
#include "pi2iserv/core/server_config.h"
#include "pi2iserv/core/session_store.h"

#include "pi2iserv/db/db_core.h"

#include "pi2iserv/commands/cmd_context.h"
#include "pi2iserv/commands/cmd_router.h"

logger_t appLogger;
static server_t *s_activeServer = NULL;

/**
 * @brief Demande l'arrêt propre du serveur sur SIGINT ou SIGTERM
 * @param sig Numéro du signal reçu
 */
static void signal_handler(int sig) {
    if (sig == SIGINT || sig == SIGTERM) {
        server_request_stop(s_activeServer);
    }
}

int main(int argc, char *argv[]) {
    const char *configPath = NULL;
    if (!config_parse_args(argc, argv, &configPath)) {
        fprintf(stderr, "Usage: %s -c|--config <config.ini>\n", argv[0]);
        return EXIT_FAILURE;
    }

    config_common_t commonCfg;
    server_config_t srvCfg;
    server_config_init_defaults(&srvCfg);

    config_error_t cfgErr = (config_error_t)config_parse_file(configPath, &commonCfg, &srvCfg, server_config_app_parser);
    if (cfgErr != CONFIG_SUCCESS) {
        config_log_error(cfgErr, configPath);
        return EXIT_FAILURE;
    }
    std_logger_init(&appLogger, logger_string_to_level(commonCfg.logging.level));
    LOG_INFO_ASYNC(LOG_MOD_MAIN, "Starting Pi2iServ (config=%s, thread_pool=%d, db=%s, session_ttl=%u, max_sessions_per_user=%zu)", configPath, srvCfg.threadPoolSize, srvCfg.database.path, srvCfg.session.ttlSeconds, srvCfg.session.maxSessionsPerUser);

    if (sodium_init() < 0) {
        LOG_FATAL_ASYNC(LOG_MOD_MAIN, "Failed to initialize libsodium");
        logger_destroy(&appLogger);
        return EXIT_FAILURE;
    }

    db_t *db = NULL;
    db_err_t dbErr = db_open(srvCfg.database.path, &db);
    if (dbErr != DB_OK) {
        LOG_FATAL_ASYNC(LOG_MOD_MAIN, "Failed to open database '%s': %s", srvCfg.database.path, db_strerror(dbErr));
        db_close(db);
        logger_destroy(&appLogger);
        return EXIT_FAILURE;
    }

    dbErr = db_migrate(db, srvCfg.database.migrationsDir, srvCfg.database.autoMigrate);
    if (dbErr != DB_OK) {
        LOG_FATAL_ASYNC(LOG_MOD_MAIN, "Database migration check/apply failed (dir=%s, auto_migrate=%s): %s",srvCfg.database.migrationsDir, srvCfg.database.autoMigrate ? "true" : "false", db_strerror(dbErr));
        db_close(db);
        logger_destroy(&appLogger);
        return EXIT_FAILURE;
    }

    session_store_t *sessions = NULL;
    session_store_err_t sessErr = session_store_create(srvCfg.session.ttlSeconds, srvCfg.session.maxSessionsPerUser, &sessions);
    if (sessErr != SESSION_STORE_OK) {
        LOG_FATAL_ASYNC(LOG_MOD_MAIN, "Failed to create session store: %s", session_store_strerror(sessErr));
        db_close(db);
        logger_destroy(&appLogger);
        return EXIT_FAILURE;
    }

    cmd_context_t cmdCtx = {
        .db = db,
        .sessions = sessions
    };

    cmd_router_t router;
    cmd_router_init_default(&router, cmd_router_auth_validate, &cmdCtx);

    server_t server;
    server_err_t srvErr = server_init(&server, &commonCfg.network, &srvCfg, cmd_router_handle_client, &router);
    if (srvErr != SERVER_OK) {
        LOG_FATAL_ASYNC(LOG_MOD_MAIN, "Failed to initialize server on %s:%u: %s", commonCfg.network.server_ip, commonCfg.network.server_port, server_strerror(srvErr));
        session_store_destroy(sessions);
        db_close(db);
        logger_destroy(&appLogger);
        return EXIT_FAILURE;
    }
    LOG_INFO_ASYNC(LOG_MOD_MAIN, "Listening on %s:%u", server.listenSession->localIp, server.listenSession->localPort);
    s_activeServer = &server;

    // todo: move signal handling to a dedicated module shared/core/syscalls
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = signal_handler;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    server_run(&server);

    LOG_INFO_ASYNC(LOG_MOD_MAIN, "Shutting down Pi2iServ...");
    s_activeServer = NULL;
    server_destroy(&server);
    session_store_destroy(sessions);
    db_close(db);
    logger_destroy(&appLogger);

    return EXIT_SUCCESS;
}
