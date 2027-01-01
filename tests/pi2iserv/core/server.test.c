/**
 * @file server.test.c
 * @brief Tests unitaires et d'intégration pour le module server de Pi2iServ.
 */

#include "unity.h"
#include "pi2iserv/core/server.h"
#include "shared/core/std_logger.h"
#include "shared/inet/data.h"
#include "shared/inet/session.h"

#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>

logger_t appLogger = {0};

typedef struct {
    sem_t lock;
    int handledCount;
} echo_ctx_t;

static int wait_sem_retry(sem_t *sem) {
    int ret;
    do {
        ret = sem_wait(sem);
    } while (ret < 0 && errno == EINTR);
    return ret;
}

static void test_echo_handler(session_t *client, void *userData) {
    echo_ctx_t *ctx = (echo_ctx_t *)userData;
    uint8_t buffer[128];
    size_t received = 0;

    inet_err_t err = data_recv(client, buffer, sizeof(buffer), &received);
    if ((err == INET_OK || err == INET_ERR_CLOSED) && received > 0) {
        data_send(client, buffer, received);
    }

    if (ctx && wait_sem_retry(&ctx->lock) == 0) {
        ctx->handledCount++;
        sem_post(&ctx->lock);
    }
}

static void *server_thread_fn(void *arg) {
    server_t *server = (server_t *)arg;
    server_run(server);
    return NULL;
}

void setUp(void) {
    memset(&appLogger, 0, sizeof(appLogger));
}

void tearDown(void) {
    memset(&appLogger, 0, sizeof(appLogger));
}

/**
 * @brief Vérifie server_strerror sur chaque code server_err_t et une valeur inconnue.
 */
void test_server_strerror(void) {
    const char *unknown = server_strerror((server_err_t)-999);
    const char *ok = server_strerror(SERVER_OK);
    const char *invalid = server_strerror(SERVER_ERR_INVALID_ARG);
    const char *listenErr = server_strerror(SERVER_ERR_LISTEN);
    const char *poolErr = server_strerror(SERVER_ERR_POOL);

    TEST_ASSERT_NOT_NULL(unknown);
    TEST_ASSERT_TRUE(strlen(unknown) > 0);
    TEST_ASSERT_NOT_NULL(ok);
    TEST_ASSERT_TRUE(strlen(ok) > 0);
    TEST_ASSERT_NOT_NULL(invalid);
    TEST_ASSERT_TRUE(strlen(invalid) > 0);
    TEST_ASSERT_NOT_NULL(listenErr);
    TEST_ASSERT_TRUE(strlen(listenErr) > 0);
    TEST_ASSERT_NOT_NULL(poolErr);
    TEST_ASSERT_TRUE(strlen(poolErr) > 0);

    TEST_ASSERT_TRUE(strcmp(ok, unknown) != 0);
    TEST_ASSERT_TRUE(strcmp(invalid, unknown) != 0);
    TEST_ASSERT_TRUE(strcmp(listenErr, unknown) != 0);
    TEST_ASSERT_TRUE(strcmp(poolErr, unknown) != 0);
}

/**
 * @brief Vérifie les gardes NULL, les arguments invalides et le rollback sur IP invalide.
 */
void test_server_null_guards_and_invalid_ip(void) {
    server_t server;
    config_network_t netCfg = {.server_ip = "127.0.0.1", .server_port = 0};
    server_config_t srvCfg = {.threadPoolSize = 2};

    TEST_ASSERT_EQUAL_INT(SERVER_ERR_INVALID_ARG, server_init(NULL, &netCfg, &srvCfg, test_echo_handler, NULL));
    TEST_ASSERT_EQUAL_INT(SERVER_ERR_INVALID_ARG, server_init(&server, NULL, &srvCfg, test_echo_handler, NULL));
    TEST_ASSERT_EQUAL_INT(SERVER_ERR_INVALID_ARG, server_init(&server, &netCfg, NULL, test_echo_handler, NULL));
    TEST_ASSERT_EQUAL_INT(SERVER_ERR_INVALID_ARG, server_init(&server, &netCfg, &srvCfg, NULL, NULL));

    server_config_t badPoolCfg = {.threadPoolSize = 0};
    TEST_ASSERT_EQUAL_INT(SERVER_ERR_INVALID_ARG, server_init(&server, &netCfg, &badPoolCfg, test_echo_handler, NULL));

    config_network_t invalidNet = {.server_ip = "999.999.999.999", .server_port = 0};
    TEST_ASSERT_EQUAL_INT(SERVER_ERR_LISTEN, server_init(&server, &invalidNet, &srvCfg, test_echo_handler, NULL));
    TEST_ASSERT_NULL(server.listenSession);
    TEST_ASSERT_FALSE(server.isRunning);

    server_run(NULL);
    server_run(&server);
    server_request_stop(NULL);
    server_destroy(NULL);
}

/**
 * @brief Vérifie server_run dans un thread avec requêtes séquentielles et concurrentes Option A.
 */
void test_server_run_option_a_and_clean_stop(void) {
    echo_ctx_t ctx = {.handledCount = 0};
    TEST_ASSERT_EQUAL_INT(0, sem_init(&ctx.lock, 0, 1));

    config_network_t netCfg = {.server_ip = "127.0.0.1", .server_port = 0};
    server_config_t srvCfg = {.threadPoolSize = 2};
    server_t server;

    TEST_ASSERT_EQUAL_INT(SERVER_OK, server_init(&server, &netCfg, &srvCfg, test_echo_handler, &ctx));
    TEST_ASSERT_NOT_NULL(server.listenSession);
    TEST_ASSERT_TRUE(server.isRunning);

    uint16_t port = server.listenSession->localPort;
    pthread_t serverThread;
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&serverThread, NULL, server_thread_fn, &server));

    const uint8_t seqPayload[] = {0x00, 0xAA, 0x00, 0x55};
    for (int i = 0; i < 2; i++) {
        session_t *client = NULL;
        uint8_t rx[sizeof(seqPayload)] = {0};
        uint8_t extra = 0;
        size_t received = 0;

        TEST_ASSERT_EQUAL_INT(INET_OK, session_connect("127.0.0.1", port, &client));
        TEST_ASSERT_EQUAL_INT(INET_OK, data_send(client, seqPayload, sizeof(seqPayload)));
        TEST_ASSERT_EQUAL_INT(0, shutdown(client->fd, SHUT_WR));
        TEST_ASSERT_EQUAL_INT(INET_OK, data_recv(client, rx, sizeof(rx), &received));
        TEST_ASSERT_EQUAL_UINT(sizeof(seqPayload), received);
        TEST_ASSERT_EQUAL_UINT8_ARRAY(seqPayload, rx, sizeof(seqPayload));
        TEST_ASSERT_EQUAL_INT(INET_ERR_CLOSED, data_recv(client, &extra, 1, &received));
        session_destroy(client);
    }

    const int concurrentCount = 4;
    session_t *clients[4] = {0};
    uint8_t payloads[4][4] = {
        {0x00, 0x01, 0x00, 0xF1},
        {0x00, 0x02, 0x00, 0xF2},
        {0x00, 0x03, 0x00, 0xF3},
        {0x00, 0x04, 0x00, 0xF4}
    };

    for (int i = 0; i < concurrentCount; i++) {
        TEST_ASSERT_EQUAL_INT(INET_OK, session_connect("127.0.0.1", port, &clients[i]));
        TEST_ASSERT_EQUAL_INT(INET_OK, data_send(clients[i], payloads[i], sizeof(payloads[i])));
        TEST_ASSERT_EQUAL_INT(0, shutdown(clients[i]->fd, SHUT_WR));
    }

    for (int i = 0; i < concurrentCount; i++) {
        uint8_t rx[4] = {0};
        uint8_t extra = 0;
        size_t received = 0;

        TEST_ASSERT_EQUAL_INT(INET_OK, data_recv(clients[i], rx, sizeof(rx), &received));
        TEST_ASSERT_EQUAL_UINT(sizeof(payloads[i]), received);
        TEST_ASSERT_EQUAL_UINT8_ARRAY(payloads[i], rx, sizeof(payloads[i]));
        TEST_ASSERT_EQUAL_INT(INET_ERR_CLOSED, data_recv(clients[i], &extra, 1, &received));
        session_destroy(clients[i]);
    }

    server_request_stop(&server);
    TEST_ASSERT_EQUAL_INT(0, pthread_join(serverThread, NULL));

    server_destroy(&server);
    TEST_ASSERT_EQUAL_INT(6, ctx.handledCount);
    TEST_ASSERT_NULL(server.listenSession);
    TEST_ASSERT_FALSE(server.isRunning);
    TEST_ASSERT_EQUAL_INT(0, server.pool.startedCount);

    server_destroy(&server);
    sem_destroy(&ctx.lock);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_server_strerror);
    RUN_TEST(test_server_null_guards_and_invalid_ip);
    RUN_TEST(test_server_run_option_a_and_clean_stop);

    return UNITY_END();
}
