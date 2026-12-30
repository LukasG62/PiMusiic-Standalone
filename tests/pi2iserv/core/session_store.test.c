/**
 * @file session_store.test.c
 * @brief Tests unitaires pour le store de sessions en mémoire de Pi2iServ
 */

#include "unity.h"
#include "pi2iserv/core/session_store.h"

#include <pthread.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    uint64_t nowMs;
} mock_clock_t;

typedef struct {
    session_store_t *store;
    int64_t userId;
    int iterations;
    bool sharedUser;
    int failures;
} thread_worker_arg_t;

/**
 * @brief Horloge mockée déterministe en millisecondes
 * @param userData Pointeur vers mock_clock_t
 * @return Horodatage courant en millisecondes
 */
static uint64_t mock_clock_now(void *userData) {
    const mock_clock_t *clk = (const mock_clock_t *)userData;
    return clk->nowMs;
}

/**
 * @brief Routine de test multi-thread exerçant issue, validate et revoke en parallèle
 * @param arg Pointeur vers thread_worker_arg_t
 * @return NULL
 */
static void *concurrency_worker(void *arg) {
    thread_worker_arg_t *w = (thread_worker_arg_t *)arg;

    for (int i = 0; i < w->iterations; i++) {
        uint8_t token[MPP_TOKEN_SIZE];
        uint32_t ttl = 0;
        session_store_err_t err = session_store_issue(w->store, w->userId, token, &ttl);
        if (err != SESSION_STORE_OK || ttl == 0) {
            w->failures++;
            continue;
        }

        int64_t uid = 0;
        err = session_store_validate(w->store, token, true, &uid);
        if (w->sharedUser) {
            if (err == SESSION_STORE_OK) {
                if (uid != w->userId) w->failures++;
            } else if (err != SESSION_STORE_ERR_NOT_FOUND) {
                w->failures++;
            }
        } else {
            if (err != SESSION_STORE_OK || uid != w->userId) w->failures++;
        }

        uid = 0;
        err = session_store_validate(w->store, token, false, &uid);
        if (w->sharedUser) {
            if (err == SESSION_STORE_OK) {
                if (uid != w->userId) w->failures++;
            } else if (err != SESSION_STORE_ERR_NOT_FOUND) {
                w->failures++;
            }
        } else {
            if (err != SESSION_STORE_OK || uid != w->userId) w->failures++;
        }

        err = session_store_revoke(w->store, token);
        if (w->sharedUser) {
            if (err != SESSION_STORE_OK && err != SESSION_STORE_ERR_NOT_FOUND) w->failures++;
        } else {
            if (err != SESSION_STORE_OK) w->failures++;
            if (session_store_validate(w->store, token, false, &uid) != SESSION_STORE_ERR_NOT_FOUND) w->failures++;
        }
    }

    return NULL;
}

void setUp(void) {
}

void tearDown(void) {
}

/**
 * @brief Vérifie les gardes NULL, arguments invalides et session_store_strerror
 */
void test_session_store_null_and_invalid_args(void) {
    session_store_destroy(NULL);
    mock_clock_t clk = {1000ULL};
    session_store_set_clock(NULL, mock_clock_now, &clk);
    session_store_set_clock(NULL, NULL, NULL);
    TEST_ASSERT_EQUAL_UINT(0U, session_store_count(NULL));

    session_store_t *store = (session_store_t *)0x1;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_INVALID_ARG, session_store_create(0, 5, &store));
    TEST_ASSERT_NULL(store);

    store = (session_store_t *)0x1;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_INVALID_ARG, session_store_create(60, 0, &store));
    TEST_ASSERT_NULL(store);

    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_INVALID_ARG, session_store_create(60, 5, NULL));

    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_create(60, 5, &store));
    TEST_ASSERT_NOT_NULL(store);

    uint8_t token[MPP_TOKEN_SIZE] = {0};
    uint32_t ttl = 0;
    int64_t userId = 0;

    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_INVALID_ARG, session_store_issue(NULL, 1, token, &ttl));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_INVALID_ARG, session_store_issue(store, 0, token, &ttl));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_INVALID_ARG, session_store_issue(store, -42, token, &ttl));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_INVALID_ARG, session_store_issue(store, 1, NULL, &ttl));

    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_INVALID_ARG, session_store_validate(NULL, token, false, &userId));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_INVALID_ARG, session_store_validate(store, NULL, false, &userId));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_INVALID_ARG, session_store_validate(store, token, false, NULL));

    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_INVALID_ARG, session_store_revoke(NULL, token));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_INVALID_ARG, session_store_revoke(store, NULL));

    const session_store_err_t codes[] = {
        SESSION_STORE_OK,
        SESSION_STORE_ERR_INVALID_ARG,
        SESSION_STORE_ERR_ALLOC,
        SESSION_STORE_ERR_INTERNAL,
        SESSION_STORE_ERR_NOT_FOUND,
        SESSION_STORE_ERR_EXPIRED,
        (session_store_err_t)-99
    };
    for (size_t i = 0; i < sizeof(codes) / sizeof(codes[0]); i++) {
        const char *msg = session_store_strerror(codes[i]);
        TEST_ASSERT_NOT_NULL(msg);
        TEST_ASSERT_GREATER_THAN_UINT(0U, strlen(msg));
    }

    session_store_destroy(store);
}

/**
 * @brief Vérifie le cycle de vie nominal (issue, validate, revoke, horloge par défaut)
 */
void test_session_store_nominal_lifecycle(void) {
    session_store_t *store = NULL;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_create(120, 5, &store));
    TEST_ASSERT_EQUAL_UINT(0U, session_store_count(store));

    uint8_t t1[MPP_TOKEN_SIZE] = {0};
    uint8_t t2[MPP_TOKEN_SIZE] = {0};
    uint32_t ttl = 0;

    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 10, t1, &ttl));
    TEST_ASSERT_EQUAL_UINT32(120U, ttl);
    TEST_ASSERT_EQUAL_UINT(1U, session_store_count(store));

    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 10, t2, NULL));
    TEST_ASSERT_EQUAL_UINT(2U, session_store_count(store));
    TEST_ASSERT_TRUE(memcmp(t1, t2, MPP_TOKEN_SIZE) != 0);

    int64_t uid = 0;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, t1, false, &uid));
    TEST_ASSERT_EQUAL_INT64(10, uid);

    uint8_t unknown[MPP_TOKEN_SIZE];
    memset(unknown, 0xAB, sizeof(unknown));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_NOT_FOUND, session_store_validate(store, unknown, false, &uid));

    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_revoke(store, t1));
    TEST_ASSERT_EQUAL_UINT(1U, session_store_count(store));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_NOT_FOUND, session_store_validate(store, t1, false, &uid));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_NOT_FOUND, session_store_revoke(store, t1));

    uid = 0;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, t2, false, &uid));
    TEST_ASSERT_EQUAL_INT64(10, uid);

    mock_clock_t clk = {5000ULL};
    session_store_set_clock(store, mock_clock_now, &clk);
    session_store_set_clock(store, NULL, NULL);

    uint8_t t3[MPP_TOKEN_SIZE] = {0};
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 20, t3, NULL));
    uid = 0;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, t3, false, &uid));
    TEST_ASSERT_EQUAL_INT64(20, uid);

    session_store_destroy(store);
}

/**
 * @brief Vérifie les frontières d'expiration, le TTL glissant et la purge paresseuse
 */
void test_session_store_expiration_and_sliding_ttl(void) {
    session_store_t *store = NULL;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_create(10, 5, &store));

    mock_clock_t clk = {100000ULL};
    session_store_set_clock(store, mock_clock_now, &clk);

    uint8_t t1[MPP_TOKEN_SIZE] = {0};
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 1, t1, NULL));

    clk.nowMs = 100000ULL + 10000ULL - 1ULL;
    int64_t uid = 0;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, t1, false, &uid));
    TEST_ASSERT_EQUAL_INT64(1, uid);

    clk.nowMs = 100000ULL + 10000ULL;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_EXPIRED, session_store_validate(store, t1, false, &uid));
    TEST_ASSERT_EQUAL_UINT(0U, session_store_count(store));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_NOT_FOUND, session_store_validate(store, t1, false, &uid));

    clk.nowMs = 200000ULL;
    uint8_t t2[MPP_TOKEN_SIZE] = {0};
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 2, t2, NULL));

    clk.nowMs = 202000ULL;
    uid = 0;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, t2, true, &uid));
    TEST_ASSERT_EQUAL_INT64(2, uid);

    clk.nowMs = 210000ULL;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, t2, false, &uid));

    clk.nowMs = 202000ULL + 10000ULL - 1ULL;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, t2, false, &uid));

    clk.nowMs = 202000ULL + 10000ULL;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_EXPIRED, session_store_validate(store, t2, true, &uid));
    TEST_ASSERT_EQUAL_UINT(0U, session_store_count(store));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_NOT_FOUND, session_store_validate(store, t2, true, &uid));

    session_store_destroy(store);
}

/**
 * @brief Vérifie l'éviction LRU de la session la plus inactive et le départage par séquence
 */
void test_session_store_lru_eviction_and_tie_break(void) {
    session_store_t *store = NULL;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_create(60, 3, &store));

    mock_clock_t clk = {1000ULL};
    session_store_set_clock(store, mock_clock_now, &clk);

    uint8_t t1[MPP_TOKEN_SIZE], t2[MPP_TOKEN_SIZE], t3[MPP_TOKEN_SIZE], t4[MPP_TOKEN_SIZE];
    int64_t uid = 0;

    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 1, t1, NULL));
    clk.nowMs = 2000ULL;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 1, t2, NULL));
    clk.nowMs = 3000ULL;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 1, t3, NULL));

    clk.nowMs = 4000ULL;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, t1, true, &uid));

    clk.nowMs = 5000ULL;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 1, t4, NULL));
    TEST_ASSERT_EQUAL_UINT(3U, session_store_count(store));

    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_NOT_FOUND, session_store_validate(store, t2, false, &uid));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, t1, false, &uid));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, t3, false, &uid));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, t4, false, &uid));
    session_store_destroy(store);

    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_create(60, 2, &store));
    clk.nowMs = 10000ULL;
    session_store_set_clock(store, mock_clock_now, &clk);

    uint8_t a1[MPP_TOKEN_SIZE], a2[MPP_TOKEN_SIZE], a3[MPP_TOKEN_SIZE];
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 1, a1, NULL));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 1, a2, NULL));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, a1, true, &uid));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 1, a3, NULL));

    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_NOT_FOUND, session_store_validate(store, a2, false, &uid));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, a1, false, &uid));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, a3, false, &uid));

    uint8_t b1[MPP_TOKEN_SIZE], b2[MPP_TOKEN_SIZE], b3[MPP_TOKEN_SIZE];
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 2, b1, NULL));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 2, b2, NULL));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 2, b3, NULL));

    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_NOT_FOUND, session_store_validate(store, b1, false, &uid));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, b2, false, &uid));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, b3, false, &uid));

    session_store_destroy(store);
}

/**
 * @brief Vérifie l'isolation multi-utilisateurs, la non-éviction par entrées expirées et le mode session unique
 */
void test_session_store_isolation_expired_non_eviction_and_single_mode(void) {
    session_store_t *store = NULL;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_create(10, 2, &store));

    mock_clock_t clk = {1000ULL};
    session_store_set_clock(store, mock_clock_now, &clk);

    uint8_t b1[MPP_TOKEN_SIZE], b2[MPP_TOKEN_SIZE];
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 2, b1, NULL));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 2, b2, NULL));

    uint8_t a1[MPP_TOKEN_SIZE], a2[MPP_TOKEN_SIZE], a3[MPP_TOKEN_SIZE], a4[MPP_TOKEN_SIZE];
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 1, a1, NULL));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 1, a2, NULL));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 1, a3, NULL));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 1, a4, NULL));

    int64_t uid = 0;
    TEST_ASSERT_EQUAL_UINT(4U, session_store_count(store));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_NOT_FOUND, session_store_validate(store, a1, false, &uid));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_NOT_FOUND, session_store_validate(store, a2, false, &uid));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, a3, false, &uid));
    TEST_ASSERT_EQUAL_INT64(1, uid);
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, a4, false, &uid));
    TEST_ASSERT_EQUAL_INT64(1, uid);
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, b1, false, &uid));
    TEST_ASSERT_EQUAL_INT64(2, uid);
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, b2, false, &uid));
    TEST_ASSERT_EQUAL_INT64(2, uid);

    clk.nowMs = 11000ULL;
    uint8_t n1[MPP_TOKEN_SIZE], n2[MPP_TOKEN_SIZE];
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 1, n1, NULL));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 1, n2, NULL));

    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, n1, false, &uid));
    TEST_ASSERT_EQUAL_INT64(1, uid);
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, n2, false, &uid));
    TEST_ASSERT_EQUAL_INT64(1, uid);
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_EXPIRED, session_store_validate(store, a3, false, &uid));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_EXPIRED, session_store_validate(store, a4, false, &uid));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_NOT_FOUND, session_store_validate(store, a3, false, &uid));
    session_store_destroy(store);

    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_create(60, 1, &store));
    clk.nowMs = 1000ULL;
    session_store_set_clock(store, mock_clock_now, &clk);

    uint8_t s1[MPP_TOKEN_SIZE], s2[MPP_TOKEN_SIZE], u2s1[MPP_TOKEN_SIZE];
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 1, s1, NULL));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, s1, false, &uid));
    TEST_ASSERT_EQUAL_INT64(1, uid);

    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 1, s2, NULL));
    TEST_ASSERT_EQUAL_UINT(1U, session_store_count(store));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_NOT_FOUND, session_store_validate(store, s1, false, &uid));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, s2, false, &uid));

    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 2, u2s1, NULL));
    TEST_ASSERT_EQUAL_UINT(2U, session_store_count(store));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, s2, false, &uid));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, u2s1, false, &uid));

    session_store_destroy(store);
}

/**
 * @brief Vérifie le redimensionnement au-delà de 64 entrées et la purge des entrées expirées avant croissance
 */
void test_session_store_rehash_and_purge_before_growth(void) {
    session_store_t *store = NULL;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_create(3600, 200, &store));

    mock_clock_t clk = {1000ULL};
    session_store_set_clock(store, mock_clock_now, &clk);

    uint8_t tokens[120][MPP_TOKEN_SIZE];
    for (size_t i = 0; i < 120U; i++) {
        int64_t userId = (int64_t)(i % 10U) + 1;
        TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, userId, tokens[i], NULL));
    }
    TEST_ASSERT_EQUAL_UINT(120U, session_store_count(store));

    for (size_t i = 0; i < 120U; i++) {
        int64_t expectedUserId = (int64_t)(i % 10U) + 1;
        int64_t uid = 0;
        TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, tokens[i], false, &uid));
        TEST_ASSERT_EQUAL_INT64(expectedUserId, uid);
    }

    for (size_t i = 0; i < 60U; i++) {
        TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_revoke(store, tokens[i]));
    }
    TEST_ASSERT_EQUAL_UINT(60U, session_store_count(store));

    for (size_t i = 0; i < 120U; i++) {
        int64_t uid = 0;
        if (i < 60U) {
            TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_NOT_FOUND, session_store_validate(store, tokens[i], false, &uid));
        } else {
            TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, tokens[i], false, &uid));
        }
    }
    session_store_destroy(store);

    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_create(10, 100, &store));
    clk.nowMs = 1000ULL;
    session_store_set_clock(store, mock_clock_now, &clk);

    uint8_t oldTokens[47][MPP_TOKEN_SIZE];
    for (size_t i = 0; i < 47U; i++) {
        TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, (int64_t)(i + 1U), oldTokens[i], NULL));
    }
    TEST_ASSERT_EQUAL_UINT(47U, session_store_count(store));

    clk.nowMs = 11000ULL;
    uint8_t freshToken[MPP_TOKEN_SIZE] = {0};
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(store, 999, freshToken, NULL));
    TEST_ASSERT_EQUAL_UINT(1U, session_store_count(store));

    int64_t uid = 0;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_NOT_FOUND, session_store_validate(store, oldTokens[0], false, &uid));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(store, freshToken, false, &uid));
    TEST_ASSERT_EQUAL_INT64(999, uid);

    session_store_destroy(store);
}

/**
 * @brief Vérifie la sûreté multi-thread sur des opérations concurrentes issue/validate/revoke
 */
void test_session_store_multithread_concurrency(void) {
    session_store_t *store = NULL;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_create(60, 2, &store));

    pthread_t threads[8];
    thread_worker_arg_t args[8];

    for (int i = 0; i < 8; i++) {
        args[i].store = store;
        args[i].userId = (i < 4) ? (int64_t)(100 + i) : 200;
        args[i].iterations = 80;
        args[i].sharedUser = (i >= 4);
        args[i].failures = 0;
        TEST_ASSERT_EQUAL_INT(0, pthread_create(&threads[i], NULL, concurrency_worker, &args[i]));
    }

    for (int i = 0; i < 8; i++) {
        TEST_ASSERT_EQUAL_INT(0, pthread_join(threads[i], NULL));
        TEST_ASSERT_EQUAL_INT(0, args[i].failures);
    }

    TEST_ASSERT_EQUAL_UINT(0U, session_store_count(store));
    session_store_destroy(store);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_session_store_null_and_invalid_args);
    RUN_TEST(test_session_store_nominal_lifecycle);
    RUN_TEST(test_session_store_expiration_and_sliding_ttl);
    RUN_TEST(test_session_store_lru_eviction_and_tie_break);
    RUN_TEST(test_session_store_isolation_expired_non_eviction_and_single_mode);
    RUN_TEST(test_session_store_rehash_and_purge_before_growth);
    RUN_TEST(test_session_store_multithread_concurrency);

    return UNITY_END();
}
