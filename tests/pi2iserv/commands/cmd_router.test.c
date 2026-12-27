/**
 * @file cmd_router.test.c
 * @brief Tests unitaires pour le routeur de commandes MPP 2.0
 */

#include "unity.h"
#include "pi2iserv/commands/cmd_router.h"
#include "pi2iserv/db/db_core.h"
#include "pi2iserv/db/db_user.h"

#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

typedef struct {
    int authCalls;
    bool lastRefreshTtl;
    uint8_t lastToken[MPP_TOKEN_SIZE];
    mpp_status_t authStatus;
    int64_t authUserId;
    int handlerCalls;
    int64_t receivedUserId;
    mpp_status_t handlerStatus;
    bool handlerAllocBody;
} mock_ctx_t;

static void open_tcp_pair(session_t **listener, session_t **client, session_t **accepted) {
    TEST_ASSERT_EQUAL_INT(INET_OK, session_listen("127.0.0.1", 0, 2, listener));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_connect("127.0.0.1", (*listener)->localPort, client));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_accept(*listener, accepted));
}

static mpp_status_t mock_auth_validator(const uint8_t token[MPP_TOKEN_SIZE], bool refreshTtl, int64_t *outUserId, void *userData) {
    mock_ctx_t *ctx = (mock_ctx_t *)userData;
    ctx->authCalls++;
    ctx->lastRefreshTtl = refreshTtl;
    memcpy(ctx->lastToken, token, MPP_TOKEN_SIZE);
    if (ctx->authStatus == MPP_STATUS_OK) *outUserId = ctx->authUserId;
    return ctx->authStatus;
}

static mpp_status_t mock_handler(const mpp_request_t *req, mpp_response_t *resp, int64_t authUserId, void *userData) {
    (void)req;
    mock_ctx_t *ctx = (mock_ctx_t *)userData;
    ctx->handlerCalls++;
    ctx->receivedUserId = authUserId;
    if (ctx->handlerAllocBody) {
        const uint8_t payload[] = {0x00, 0x42, 0xFF};
        resp->body = malloc(sizeof(payload));
        if (!resp->body) return MPP_STATUS_INTERNAL_ERROR;
        memcpy(resp->body, payload, sizeof(payload));
        resp->bodyLen = sizeof(payload);
    }
    return ctx->handlerStatus;
}

void setUp(void) {
}

void tearDown(void) {
}

/**
 * @brief Vérifie les gardes NULL du routeur
 */
void test_cmd_router_null_safety(void) {
    cmd_router_init_default(NULL, NULL, NULL);

    cmd_router_t router;
    cmd_router_init_default(&router, NULL, NULL);
    cmd_router_handle_client(NULL, &router);
    cmd_router_handle_client(NULL, NULL);

    session_t *listener = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;
    open_tcp_pair(&listener, &client, &accepted);
    cmd_router_handle_client(accepted, NULL);
    session_destroy(accepted);
    session_destroy(client);
    session_destroy(listener);
}

/**
 * @brief Vérifie le traitement nominal de la commande PING via le routeur par défaut
 */
void test_cmd_router_ping_nominal(void) {
    session_t *listener = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;
    open_tcp_pair(&listener, &client, &accepted);

    cmd_router_t router;
    cmd_router_init_default(&router, NULL, NULL);

    mpp_request_t req = {MPP_OP_PING, false, {0}, NULL, 0};
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_request(client, &req));
    cmd_router_handle_client(accepted, &router);
    session_destroy(accepted);

    mpp_response_t resp = {0};
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_recv_response(client, &resp));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_OK, resp.status);
    TEST_ASSERT_NULL(resp.body);
    TEST_ASSERT_EQUAL_UINT32(0, resp.bodyLen);

    mpp_response_destroy(&resp);
    session_destroy(client);
    session_destroy(listener);
}

/**
 * @brief Vérifie le rejet de PING avec corps non vide ou jeton
 */
void test_cmd_router_ping_invalid_variants(void) {
    cmd_router_t router;
    cmd_router_init_default(&router, NULL, NULL);

    session_t *listener = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;
    open_tcp_pair(&listener, &client, &accepted);

    uint8_t byte = 0x01;
    mpp_request_t reqBody = {MPP_OP_PING, false, {0}, &byte, 1};
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_request(client, &reqBody));
    cmd_router_handle_client(accepted, &router);
    session_destroy(accepted);

    mpp_response_t resp = {0};
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_recv_response(client, &resp));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_BAD_FRAME, resp.status);
    TEST_ASSERT_EQUAL_UINT32(0, resp.bodyLen);
    mpp_response_destroy(&resp);
    session_destroy(client);
    session_destroy(listener);

    open_tcp_pair(&listener, &client, &accepted);
    mpp_request_t reqTok = {MPP_OP_PING, true, {0x11}, NULL, 0};
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_request(client, &reqTok));
    cmd_router_handle_client(accepted, &router);
    session_destroy(accepted);

    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_recv_response(client, &resp));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_BAD_FRAME, resp.status);
    TEST_ASSERT_EQUAL_UINT32(0, resp.bodyLen);
    mpp_response_destroy(&resp);
    session_destroy(client);
    session_destroy(listener);
}

/**
 * @brief Vérifie qu'une connexion fermée vide ne produit aucune réponse
 */
void test_cmd_router_empty_closed_connection(void) {
    session_t *listener = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;
    open_tcp_pair(&listener, &client, &accepted);

    cmd_router_t router;
    cmd_router_init_default(&router, NULL, NULL);

    TEST_ASSERT_EQUAL_INT(0, shutdown(client->fd, SHUT_WR));
    cmd_router_handle_client(accepted, &router);
    session_destroy(accepted);

    mpp_response_t resp = {0};
    TEST_ASSERT_EQUAL_INT(MPP_ERR_CLOSED, mpp_recv_response(client, &resp));
    session_destroy(client);
    session_destroy(listener);
}

/**
 * @brief Vérifie les réponses UNKNOWN_OPCODE sur opcode absent, handler NULL ou table NULL
 */
void test_cmd_router_unknown_opcode(void) {
    session_t *listener = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;
    mpp_request_t req = {MPP_OP_LIST_MUSIC, false, {0}, NULL, 0};
    mpp_response_t resp = {0};

    cmd_router_t defaultRouter;
    cmd_router_init_default(&defaultRouter, NULL, NULL);
    open_tcp_pair(&listener, &client, &accepted);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_request(client, &req));
    cmd_router_handle_client(accepted, &defaultRouter);
    session_destroy(accepted);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_recv_response(client, &resp));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_UNKNOWN_OPCODE, resp.status);
    mpp_response_destroy(&resp);
    session_destroy(client);
    session_destroy(listener);

    const cmd_route_t nullHandlerRoutes[CMD_ROUTER_TABLE_SIZE] = {
        [MPP_OP_LIST_MUSIC] = {false, false, NULL}
    };
    cmd_router_t nullHandlerRouter = {&nullHandlerRoutes, NULL, NULL};
    open_tcp_pair(&listener, &client, &accepted);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_request(client, &req));
    cmd_router_handle_client(accepted, &nullHandlerRouter);
    session_destroy(accepted);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_recv_response(client, &resp));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_UNKNOWN_OPCODE, resp.status);
    mpp_response_destroy(&resp);
    session_destroy(client);
    session_destroy(listener);

    cmd_router_t nullTableRouter = {NULL, NULL, NULL};
    open_tcp_pair(&listener, &client, &accepted);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_request(client, &req));
    cmd_router_handle_client(accepted, &nullTableRouter);
    session_destroy(accepted);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_recv_response(client, &resp));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_UNKNOWN_OPCODE, resp.status);
    mpp_response_destroy(&resp);
    session_destroy(client);
    session_destroy(listener);
}

static mpp_status_t send_raw_and_read_status(const uint8_t *raw, size_t rawLen) {
    session_t *listener = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;
    open_tcp_pair(&listener, &client, &accepted);

    cmd_router_t router;
    cmd_router_init_default(&router, NULL, NULL);

    TEST_ASSERT_EQUAL_INT(INET_OK, data_send(client, raw, rawLen));
    cmd_router_handle_client(accepted, &router);
    session_destroy(accepted);

    mpp_response_t resp = {0};
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_recv_response(client, &resp));
    TEST_ASSERT_EQUAL_UINT32(0, resp.bodyLen);
    mpp_status_t status = resp.status;
    mpp_response_destroy(&resp);
    session_destroy(client);
    session_destroy(listener);
    return status;
}

/**
 * @brief Vérifie le rejet d'en-têtes invalides avec et sans octets excédentaires
 */
void test_cmd_router_header_errors_and_trailing_bytes(void) {
    const uint8_t badVer[MPP_HEADER_SIZE] = {0x50, 0x49, 0x10, 0x01, 0x00, 0x00, 0x00, 0x00};
    const uint8_t badMagic[MPP_HEADER_SIZE] = {0xDE, 0xAD, 0x20, 0x01, 0x00, 0x00, 0x00, 0x00};
    uint32_t overLen = MPP_MAX_BODY_SIZE + 1U;
    const uint8_t tooLarge[MPP_HEADER_SIZE] = {
        0x50, 0x49, 0x20, 0x01,
        (uint8_t)((overLen >> 24) & 0xFFU),
        (uint8_t)((overLen >> 16) & 0xFFU),
        (uint8_t)((overLen >> 8) & 0xFFU),
        (uint8_t)(overLen & 0xFFU)
    };

    TEST_ASSERT_EQUAL_INT(MPP_STATUS_BAD_VERSION, send_raw_and_read_status(badVer, sizeof(badVer)));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_BAD_FRAME, send_raw_and_read_status(badMagic, sizeof(badMagic)));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_PAYLOAD_TOO_LARGE, send_raw_and_read_status(tooLarge, sizeof(tooLarge)));

    uint8_t withTrailing[MPP_HEADER_SIZE + 1024];
    memcpy(withTrailing, badVer, MPP_HEADER_SIZE);
    memset(withTrailing + MPP_HEADER_SIZE, 0xCC, 1024);
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_BAD_VERSION, send_raw_and_read_status(withTrailing, sizeof(withTrailing)));

    memcpy(withTrailing, tooLarge, MPP_HEADER_SIZE);
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_PAYLOAD_TOO_LARGE, send_raw_and_read_status(withTrailing, sizeof(withTrailing)));
}

/**
 * @brief Vérifie le routage d'une commande authentifiée avec validateur mocké
 */
void test_cmd_router_auth_routes(void) {
    const cmd_route_t routes[CMD_ROUTER_TABLE_SIZE] = {
        [MPP_OP_LIST_MUSIC] = {true, true, mock_handler}
    };
    uint8_t token[MPP_TOKEN_SIZE];
    for (size_t i = 0; i < MPP_TOKEN_SIZE; i++) token[i] = (uint8_t)(0xA0U + i);

    mock_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    cmd_router_t router = {&routes, mock_auth_validator, &ctx};

    session_t *listener = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;
    mpp_response_t resp = {0};

    open_tcp_pair(&listener, &client, &accepted);
    mpp_request_t noTokReq = {MPP_OP_LIST_MUSIC, false, {0}, NULL, 0};
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_request(client, &noTokReq));
    cmd_router_handle_client(accepted, &router);
    session_destroy(accepted);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_recv_response(client, &resp));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_UNAUTHORIZED, resp.status);
    TEST_ASSERT_EQUAL_INT(0, ctx.authCalls);
    TEST_ASSERT_EQUAL_INT(0, ctx.handlerCalls);
    mpp_response_destroy(&resp);
    session_destroy(client);
    session_destroy(listener);

    cmd_router_t noValidatorRouter = {&routes, NULL, &ctx};
    mpp_request_t tokReq = {0};
    tokReq.opCode = MPP_OP_LIST_MUSIC;
    tokReq.hasToken = true;
    memcpy(tokReq.token, token, MPP_TOKEN_SIZE);

    open_tcp_pair(&listener, &client, &accepted);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_request(client, &tokReq));
    cmd_router_handle_client(accepted, &noValidatorRouter);
    session_destroy(accepted);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_recv_response(client, &resp));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_INTERNAL_ERROR, resp.status);
    TEST_ASSERT_EQUAL_INT(0, ctx.handlerCalls);
    mpp_response_destroy(&resp);
    session_destroy(client);
    session_destroy(listener);

    memset(&ctx, 0, sizeof(ctx));
    ctx.authStatus = MPP_STATUS_TOKEN_EXPIRED;
    open_tcp_pair(&listener, &client, &accepted);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_request(client, &tokReq));
    cmd_router_handle_client(accepted, &router);
    session_destroy(accepted);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_recv_response(client, &resp));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_TOKEN_EXPIRED, resp.status);
    TEST_ASSERT_EQUAL_INT(1, ctx.authCalls);
    TEST_ASSERT_TRUE(ctx.lastRefreshTtl);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(token, ctx.lastToken, MPP_TOKEN_SIZE);
    TEST_ASSERT_EQUAL_INT(0, ctx.handlerCalls);
    mpp_response_destroy(&resp);
    session_destroy(client);
    session_destroy(listener);

    memset(&ctx, 0, sizeof(ctx));
    ctx.authStatus = MPP_STATUS_OK;
    ctx.authUserId = 42;
    ctx.handlerStatus = MPP_STATUS_OK;
    ctx.handlerAllocBody = true;
    open_tcp_pair(&listener, &client, &accepted);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_request(client, &tokReq));
    cmd_router_handle_client(accepted, &router);
    session_destroy(accepted);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_recv_response(client, &resp));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_OK, resp.status);
    TEST_ASSERT_EQUAL_INT(1, ctx.authCalls);
    TEST_ASSERT_EQUAL_INT(1, ctx.handlerCalls);
    TEST_ASSERT_EQUAL_INT64(42, ctx.receivedUserId);
    const uint8_t expectedBody[] = {0x00, 0x42, 0xFF};
    TEST_ASSERT_EQUAL_UINT32(sizeof(expectedBody), resp.bodyLen);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expectedBody, resp.body, sizeof(expectedBody));
    mpp_response_destroy(&resp);
    session_destroy(client);
    session_destroy(listener);

    memset(&ctx, 0, sizeof(ctx));
    ctx.authStatus = MPP_STATUS_OK;
    ctx.authUserId = 42;
    ctx.handlerStatus = MPP_STATUS_NOT_FOUND;
    ctx.handlerAllocBody = true;
    open_tcp_pair(&listener, &client, &accepted);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_request(client, &tokReq));
    cmd_router_handle_client(accepted, &router);
    session_destroy(accepted);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_recv_response(client, &resp));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_NOT_FOUND, resp.status);
    TEST_ASSERT_EQUAL_UINT32(0, resp.bodyLen);
    TEST_ASSERT_NULL(resp.body);
    mpp_response_destroy(&resp);
    session_destroy(client);
    session_destroy(listener);
}

/**
 * @brief Vérifie le routage TCP bout-en-bout de MPP_OP_REGISTER (création, doublon et HAS_TOKEN)
 */
void test_cmd_router_register_e2e(void) {
    db_t *db = NULL;
    TEST_ASSERT_EQUAL_INT(DB_OK, db_open(":memory:", &db));
    TEST_ASSERT_EQUAL_INT(DB_OK, db_migrate(db, PI2ISERV_MIGRATIONS_DIR, true));

    cmd_router_t router;
    cmd_router_init_default(&router, NULL, db);

    uint8_t body[128];
    mpp_writer_t writer;
    mpp_writer_init(&writer, body, sizeof(body));
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_write_str8(&writer, "alice", 5));
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_write_str8(&writer, "pass1234", 8));

    mpp_request_t req = {MPP_OP_REGISTER, false, {0}, body, (uint32_t)writer.offset};
    mpp_response_t resp = {0};
    session_t *listener = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;

    open_tcp_pair(&listener, &client, &accepted);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_request(client, &req));
    cmd_router_handle_client(accepted, &router);
    session_destroy(accepted);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_recv_response(client, &resp));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_CREATED, resp.status);
    TEST_ASSERT_EQUAL_UINT32(0, resp.bodyLen);
    TEST_ASSERT_NULL(resp.body);
    mpp_response_destroy(&resp);
    session_destroy(client);
    session_destroy(listener);

    db_user_t stored;
    TEST_ASSERT_EQUAL_INT(DB_OK, db_user_find_by_username(db, "alice", &stored));
    TEST_ASSERT_EQUAL_INT(0, strncmp(stored.password, "$argon2id$", 10));

    open_tcp_pair(&listener, &client, &accepted);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_request(client, &req));
    cmd_router_handle_client(accepted, &router);
    session_destroy(accepted);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_recv_response(client, &resp));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_CONFLICT_USER, resp.status);
    TEST_ASSERT_EQUAL_UINT32(0, resp.bodyLen);
    mpp_response_destroy(&resp);
    session_destroy(client);
    session_destroy(listener);

    uint8_t body2[128];
    mpp_writer_init(&writer, body2, sizeof(body2));
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_write_str8(&writer, "charlie", 7));
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_write_str8(&writer, "pass1234", 8));
    mpp_request_t tokReq = {MPP_OP_REGISTER, true, {0x42}, body2, (uint32_t)writer.offset};

    open_tcp_pair(&listener, &client, &accepted);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_request(client, &tokReq));
    cmd_router_handle_client(accepted, &router);
    session_destroy(accepted);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_recv_response(client, &resp));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_BAD_FRAME, resp.status);
    TEST_ASSERT_EQUAL_UINT32(0, resp.bodyLen);
    mpp_response_destroy(&resp);
    session_destroy(client);
    session_destroy(listener);

    TEST_ASSERT_EQUAL_INT(DB_ERR_NOT_FOUND, db_user_find_by_username(db, "charlie", &stored));
    db_close(db);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_cmd_router_null_safety);
    RUN_TEST(test_cmd_router_ping_nominal);
    RUN_TEST(test_cmd_router_ping_invalid_variants);
    RUN_TEST(test_cmd_router_empty_closed_connection);
    RUN_TEST(test_cmd_router_unknown_opcode);
    RUN_TEST(test_cmd_router_header_errors_and_trailing_bytes);
    RUN_TEST(test_cmd_router_auth_routes);
    RUN_TEST(test_cmd_router_register_e2e);

    return UNITY_END();
}

