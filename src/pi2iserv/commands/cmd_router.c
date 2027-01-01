#include "pi2iserv/commands/cmd_router.h"

#include <errno.h>
#include <sys/socket.h>

#include "pi2iserv/commands/cmd_context.h"
#include "pi2iserv/commands/cmd_login.h"
#include "pi2iserv/commands/cmd_logout.h"
#include "pi2iserv/commands/cmd_ping.h"
#include "pi2iserv/commands/cmd_register.h"

#define CMD_ROUTER_DRAIN_LIMIT 4096U
#define CMD_ROUTER_GET_ROUTE(router, opCode) \
    (((router)->routes && (unsigned int)(opCode) < CMD_ROUTER_TABLE_SIZE) \
        ? &(*(router)->routes)[(unsigned int)(opCode)] \
        : NULL)

static const cmd_route_t s_defaultRoutes[CMD_ROUTER_TABLE_SIZE] = {
    [MPP_OP_PING] = {false, false, cmd_ping_handle},
    [MPP_OP_REGISTER] = {false, false, cmd_register_handle},
    [MPP_OP_LOGIN] = {false, false, cmd_login_handle},
    [MPP_OP_LOGOUT] = {true, false, cmd_logout_handle}
};

/**
 * @brief Envoie une réponse d'erreur de protocole et vide les octets restant dans la socket pour éviter un TCP RST au close()
 */
static void send_protocol_error_and_drain(session_t *client, mpp_status_t status) {
    mpp_response_t resp = {status, NULL, 0};
    if (mpp_send_response(client, &resp) != MPP_OK) return;
    shutdown(client->fd, SHUT_WR);

    uint8_t discard[512];
    size_t drained = 0;
    while (drained < CMD_ROUTER_DRAIN_LIMIT) {
        size_t toRead = CMD_ROUTER_DRAIN_LIMIT - drained;
        if (toRead > sizeof(discard)) toRead = sizeof(discard);

        ssize_t n;
        do {
            n = recv(client->fd, discard, toRead, MSG_DONTWAIT);
        } while (n < 0 && errno == EINTR);

        if (n <= 0) break;
        drained += (size_t)n;
    }
}

/**
 * @brief Dispatche une requête MPP vers son handler après validation d'authentification
 * @param router Configuration du routeur
 * @param req Requête MPP décodée
 * @param resp Réponse MPP à remplir
 * @return Statut MPP de réponse
 */
static mpp_status_t dispatch_request(const cmd_router_t *router, const mpp_request_t *req, mpp_response_t *resp) {
    const cmd_route_t *route = CMD_ROUTER_GET_ROUTE(router, req->opCode);
    if (!route || !route->handler) return MPP_STATUS_UNKNOWN_OPCODE;

    int64_t authUserId = -1;
    if (route->requiresAuth) {
        if (!req->hasToken) return MPP_STATUS_UNAUTHORIZED;
        if (!router->authValidator) return MPP_STATUS_INTERNAL_ERROR;

        mpp_status_t authStatus = router->authValidator(req->token, route->refreshTtl, &authUserId, router->appContext);
        if (authStatus != MPP_STATUS_OK) return authStatus;
    } else if (req->hasToken) {
        return MPP_STATUS_BAD_FRAME;
    }

    return route->handler(req, resp, authUserId, router->appContext);
}

void cmd_router_init_default(cmd_router_t *router, cmd_auth_fn authValidator, void *appContext) {
    if (!router) return;
    router->routes = &s_defaultRoutes;
    router->authValidator = authValidator;
    router->appContext = appContext;
}

mpp_status_t cmd_router_auth_validate(const uint8_t token[MPP_TOKEN_SIZE], bool refreshTtl, int64_t *outUserId, void *userData) {
    const cmd_context_t *ctx = (const cmd_context_t *)userData;
    if (!token || !outUserId || !ctx || !ctx->sessions) return MPP_STATUS_INTERNAL_ERROR;

    session_store_err_t err = session_store_validate(ctx->sessions, token, refreshTtl, outUserId);
    switch (err) {
        case SESSION_STORE_OK: return MPP_STATUS_OK;
        case SESSION_STORE_ERR_NOT_FOUND: return MPP_STATUS_UNAUTHORIZED;
        case SESSION_STORE_ERR_EXPIRED: return MPP_STATUS_TOKEN_EXPIRED;
        default: return MPP_STATUS_INTERNAL_ERROR;
    }
}

void cmd_router_handle_client(session_t *client, void *userData) {
    if (!client || client->fd < 0 || client->mode != SESSION_MODE_TCP || !userData) return;

    const cmd_router_t *router = (const cmd_router_t *)userData;
    mpp_request_t req = {0};
    mpp_err_t recvErr = mpp_recv_request(client, &req);

    if (recvErr != MPP_OK) {
        if (recvErr == MPP_ERR_CLOSED || recvErr == MPP_ERR_IO || recvErr == MPP_ERR_INVALID_ARG) return;

        mpp_status_t status;
        switch (recvErr) {
            case MPP_ERR_BAD_VERSION: status = MPP_STATUS_BAD_VERSION; break;
            case MPP_ERR_PAYLOAD_TOO_LARGE: status = MPP_STATUS_PAYLOAD_TOO_LARGE; break;
            case MPP_ERR_BAD_FRAME: status = MPP_STATUS_BAD_FRAME; break;
            default: status = MPP_STATUS_INTERNAL_ERROR; break;
        }
        send_protocol_error_and_drain(client, status);
        return;
    }

    mpp_response_t resp = {MPP_STATUS_INTERNAL_ERROR, NULL, 0};
    resp.status = dispatch_request(router, &req, &resp);

    if (resp.status != MPP_STATUS_OK && resp.status != MPP_STATUS_CREATED) {
        mpp_status_t errStatus = resp.status;
        mpp_response_destroy(&resp);
        resp.status = errStatus;
    }

    mpp_send_response(client, &resp);
    mpp_response_destroy(&resp);
    mpp_request_destroy(&req);
}
