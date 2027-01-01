/**
 * @file worker_pool.test.c
 * @brief Tests unitaires pour le pool de threads workers de Pi2iServ.
 */

#include "unity.h"
#include "pi2iserv/core/worker_pool.h"
#include "shared/core/std_logger.h"
#include "shared/inet/data.h"
#include "shared/inet/session.h"

#include <errno.h>
#include <semaphore.h>
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>

logger_t appLogger = {0};

typedef struct {
    sem_t lock;
    sem_t done;
    int count;
} counter_ctx_t;

typedef struct {
    sem_t entered;
    inet_err_t recvResult;
} block_ctx_t;

static int wait_sem_retry(sem_t *sem) {
    int ret;
    do {
        ret = sem_wait(sem);
    } while (ret < 0 && errno == EINTR);
    return ret;
}

static void noop_handler(session_t *client, void *userData) {
    (void)client;
    (void)userData;
}

static void counting_echo_handler(session_t *client, void *userData) {
    counter_ctx_t *ctx = (counter_ctx_t *)userData;
    uint8_t buffer[64];
    size_t received = 0;

    inet_err_t err = data_recv(client, buffer, sizeof(buffer), &received);
    if ((err == INET_OK || err == INET_ERR_CLOSED) && received > 0) {
        data_send(client, buffer, received);
    }

    if (ctx) {
        if (wait_sem_retry(&ctx->lock) == 0) {
            ctx->count++;
            sem_post(&ctx->lock);
        }
        sem_post(&ctx->done);
    }
}

static void blocking_handler(session_t *client, void *userData) {
    block_ctx_t *ctx = (block_ctx_t *)userData;
    uint8_t buffer[64];
    size_t received = 0;

    sem_post(&ctx->entered);
    ctx->recvResult = data_recv(client, buffer, sizeof(buffer), &received);
}

void setUp(void) {
    memset(&appLogger, 0, sizeof(appLogger));
}

void tearDown(void) {
    memset(&appLogger, 0, sizeof(appLogger));
}

/**
 * @brief Vérifie les gardes NULL, threadCount invalide et l'idempotence de worker_pool_stop.
 */
void test_worker_pool_null_and_invalid_guards(void) {
    worker_pool_t pool;
    memset(&pool, 0, sizeof(pool));

    TEST_ASSERT_FALSE(worker_pool_start(NULL, 2, noop_handler, NULL));
    TEST_ASSERT_FALSE(worker_pool_start(&pool, 0, noop_handler, NULL));
    TEST_ASSERT_FALSE(worker_pool_start(&pool, -4, noop_handler, NULL));
    TEST_ASSERT_FALSE(worker_pool_start(&pool, 2, NULL, NULL));

    session_t *listener = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;
    TEST_ASSERT_EQUAL_INT(INET_OK, session_listen("127.0.0.1", 0, 2, &listener));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_connect("127.0.0.1", listener->localPort, &client));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_accept(listener, &accepted));

    TEST_ASSERT_FALSE(worker_pool_push(NULL, accepted));
    TEST_ASSERT_FALSE(worker_pool_push(&pool, NULL));
    TEST_ASSERT_FALSE(worker_pool_push(&pool, accepted));

    worker_pool_stop(NULL);
    worker_pool_stop(&pool);
    worker_pool_stop(&pool);

    session_destroy(accepted);
    session_destroy(client);
    session_destroy(listener);
}

/**
 * @brief Vérifie l'exécution concurrente du callback et la fermeture Option A par les workers.
 */
void test_worker_pool_concurrent_and_option_a_close(void) {
    const int clientCount = 4;
    counter_ctx_t ctx = {.count = 0};
    TEST_ASSERT_EQUAL_INT(0, sem_init(&ctx.lock, 0, 1));
    TEST_ASSERT_EQUAL_INT(0, sem_init(&ctx.done, 0, 0));

    session_t *listener = NULL;
    TEST_ASSERT_EQUAL_INT(INET_OK, session_listen("127.0.0.1", 0, clientCount, &listener));

    worker_pool_t pool;
    TEST_ASSERT_TRUE(worker_pool_start(&pool, 2, counting_echo_handler, &ctx));
    TEST_ASSERT_EQUAL_INT(2, pool.startedCount);

    session_t *clients[4] = {0};
    session_t *accepted[4] = {0};
    const uint8_t payload[] = {0x00, 0x42, 0x7F, 0x00, 0xFF};

    for (int i = 0; i < clientCount; i++) {
        TEST_ASSERT_EQUAL_INT(INET_OK, session_connect("127.0.0.1", listener->localPort, &clients[i]));
        TEST_ASSERT_EQUAL_INT(INET_OK, session_accept(listener, &accepted[i]));
        TEST_ASSERT_TRUE(worker_pool_push(&pool, accepted[i]));
        accepted[i] = NULL;
        TEST_ASSERT_EQUAL_INT(INET_OK, data_send(clients[i], payload, sizeof(payload)));
        TEST_ASSERT_EQUAL_INT(0, shutdown(clients[i]->fd, SHUT_WR));
    }

    for (int i = 0; i < clientCount; i++) {
        uint8_t rx[sizeof(payload)] = {0};
        uint8_t extra = 0;
        size_t received = 0;

        TEST_ASSERT_EQUAL_INT(INET_OK, data_recv(clients[i], rx, sizeof(rx), &received));
        TEST_ASSERT_EQUAL_UINT(sizeof(payload), received);
        TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, rx, sizeof(payload));
        TEST_ASSERT_EQUAL_INT(INET_ERR_CLOSED, data_recv(clients[i], &extra, 1, &received));
        TEST_ASSERT_EQUAL_UINT(0, received);
    }

    for (int i = 0; i < clientCount; i++) {
        TEST_ASSERT_EQUAL_INT(0, wait_sem_retry(&ctx.done));
    }

    worker_pool_stop(&pool);
    TEST_ASSERT_EQUAL_INT(clientCount, ctx.count);
    TEST_ASSERT_EQUAL_INT(0, pool.startedCount);
    TEST_ASSERT_NULL(pool.threads);
    TEST_ASSERT_NULL(pool.activeClients);
    TEST_ASSERT_FALSE(pool.isRunning);

    for (int i = 0; i < clientCount; i++) {
        session_destroy(clients[i]);
    }
    session_destroy(listener);
    sem_destroy(&ctx.done);
    sem_destroy(&ctx.lock);
}

/**
 * @brief Vérifie que worker_pool_stop interrompt proprement un worker bloqué sur un client silencieux.
 */
void test_worker_pool_stop_unblocks_silent_client(void) {
    block_ctx_t ctx = {.recvResult = INET_OK};
    TEST_ASSERT_EQUAL_INT(0, sem_init(&ctx.entered, 0, 0));

    session_t *listener = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;
    TEST_ASSERT_EQUAL_INT(INET_OK, session_listen("127.0.0.1", 0, 2, &listener));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_connect("127.0.0.1", listener->localPort, &client));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_accept(listener, &accepted));

    worker_pool_t pool;
    TEST_ASSERT_TRUE(worker_pool_start(&pool, 1, blocking_handler, &ctx));
    TEST_ASSERT_TRUE(worker_pool_push(&pool, accepted));

    TEST_ASSERT_EQUAL_INT(0, wait_sem_retry(&ctx.entered));

    worker_pool_stop(&pool);
    TEST_ASSERT_EQUAL_INT(INET_ERR_CLOSED, ctx.recvResult);
    TEST_ASSERT_EQUAL_INT(0, pool.startedCount);
    TEST_ASSERT_NULL(pool.threads);
    TEST_ASSERT_NULL(pool.activeClients);

    uint8_t extra = 0;
    size_t received = 0;
    TEST_ASSERT_EQUAL_INT(INET_ERR_CLOSED, data_recv(client, &extra, 1, &received));

    session_destroy(client);
    session_destroy(listener);
    sem_destroy(&ctx.entered);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_worker_pool_null_and_invalid_guards);
    RUN_TEST(test_worker_pool_concurrent_and_option_a_close);
    RUN_TEST(test_worker_pool_stop_unblocks_silent_client);

    return UNITY_END();
}
