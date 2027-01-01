#include "pi2iserv/core/server.h"

#include <string.h>
#include <sys/socket.h>

#include "shared/core/std_logger.h"

const char *server_strerror(server_err_t err) {
    switch (err) {
        case SERVER_OK: return "Success";
        case SERVER_ERR_INVALID_ARG: return "Invalid argument";
        case SERVER_ERR_LISTEN: return "Failed to open listening socket";
        case SERVER_ERR_POOL: return "Failed to start worker pool";
        default: return "Unknown server error";
    }
}

server_err_t server_init(server_t *server, const config_network_t *netConfig, const server_config_t *srvConfig, worker_client_handler_fn handler, void *userData) {
    if (!server) return SERVER_ERR_INVALID_ARG;
    if (!netConfig || !srvConfig || !handler || srvConfig->threadPoolSize <= 0) return SERVER_ERR_INVALID_ARG;

    memset(server, 0, sizeof(*server));

    inet_err_t listenErr = session_listen(netConfig->server_ip, netConfig->server_port, srvConfig->threadPoolSize, &server->listenSession);
    if (listenErr != INET_OK) {
        server->listenSession = NULL;
        return SERVER_ERR_LISTEN;
    }

    if (!worker_pool_start(&server->pool, srvConfig->threadPoolSize, handler, userData)) {
        session_destroy(server->listenSession);
        server->listenSession = NULL;
        return SERVER_ERR_POOL;
    }

    server->isRunning = true;
    return SERVER_OK;
}

void server_run(server_t *server) {
    if (!server || !server->listenSession) return;

    while (server->isRunning) {
        session_t *client = NULL;
        inet_err_t err = session_accept(server->listenSession, &client);
        if (err != INET_OK) {
            if (!server->isRunning) break;
            LOG_WARNING_ASYNC(LOG_MOD_INET, "Accept failed: %s", inet_strerror(err));
            continue;
        }

        if (client) {
            LOG_INFO_ASYNC(LOG_MOD_INET, "Client connected from %s:%u", client->peerIp, client->peerPort);
            if (!worker_pool_push(&server->pool, client)) {
                session_destroy(client);
            }
        }
    }
}

void server_request_stop(server_t *server) {
    if (!server) return;

    server->isRunning = false;
    if (server->listenSession && server->listenSession->fd >= 0) {
        shutdown(server->listenSession->fd, SHUT_RDWR);
    }
}

void server_destroy(server_t *server) {
    if (!server) return;
    server_request_stop(server);
    worker_pool_stop(&server->pool);
    session_destroy(server->listenSession);
    server->listenSession = NULL;
}
