/**
 * @file db_user.test.c
 * @brief Tests unitaires pour le repository SQLite users de Pi2iServ
 */

#include "unity.h"
#include "pi2iserv/db/db_core.h"
#include "pi2iserv/db/db_user.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>

#define CONCURRENT_THREADS 4
#define USERS_PER_THREAD 10

typedef struct {
    db_t *db;
    int threadIndex;
    int uniqueOk;
    db_err_t raceErr;
} worker_arg_t;

static db_t *s_db = NULL;

/**
 * @brief Routine thread de test insérant des comptes uniques et un compte en conflit
 * @param arg Pointeur vers worker_arg_t
 * @return NULL
 */
static void *concurrent_insert_worker(void *arg) {
    worker_arg_t *w = (worker_arg_t *)arg;
    w->uniqueOk = 0;

    for (int i = 0; i < USERS_PER_THREAD; i++) {
        char name[64];
        snprintf(name, sizeof(name), "worker_%d_user_%d", w->threadIndex, i);
        if (db_user_create(w->db, name, "$argon2id$concurrent", NULL) == DB_OK) {
            w->uniqueOk++;
        }
    }

    w->raceErr = db_user_create(w->db, "shared_race_user", "$argon2id$race", NULL);
    return NULL;
}

void setUp(void) {
    s_db = NULL;
    TEST_ASSERT_EQUAL_INT(DB_OK, db_open(":memory:", &s_db));
    TEST_ASSERT_EQUAL_INT(DB_OK, db_migrate(s_db, PI2ISERV_MIGRATIONS_DIR, true));
}

void tearDown(void) {
    db_close(s_db);
    s_db = NULL;
}

/**
 * @brief Vérifie les gardes NULL, chaînes vides et dépassements de bornes
 */
void test_db_user_null_and_invalid_args(void) {
    db_t uninit = {0};
    db_user_t user;
    int64_t id = 0;

    char tooLongUser[DB_USER_USERNAME_MAX + 2];
    memset(tooLongUser, 'a', DB_USER_USERNAME_MAX + 1);
    tooLongUser[DB_USER_USERNAME_MAX + 1] = '\0';

    char tooLongPass[DB_USER_PASSWORD_MAX + 2];
    memset(tooLongPass, 'p', DB_USER_PASSWORD_MAX + 1);
    tooLongPass[DB_USER_PASSWORD_MAX + 1] = '\0';

    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_user_create(NULL, "bob", "hash", &id));
    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_user_create(&uninit, "bob", "hash", &id));
    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_user_create(s_db, NULL, "hash", &id));
    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_user_create(s_db, "", "hash", &id));
    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_user_create(s_db, "bob", NULL, &id));
    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_user_create(s_db, "bob", "", &id));
    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_user_create(s_db, tooLongUser, "hash", &id));
    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_user_create(s_db, "bob", tooLongPass, &id));

    memset(&user, 0xAA, sizeof(user));
    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_user_find_by_username(NULL, "bob", &user));
    TEST_ASSERT_EQUAL_INT64(0, user.id);
    TEST_ASSERT_EQUAL_STRING("", user.username);
    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_user_find_by_username(&uninit, "bob", &user));
    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_user_find_by_username(s_db, NULL, &user));
    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_user_find_by_username(s_db, "", &user));
    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_user_find_by_username(s_db, "bob", NULL));
    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_user_find_by_username(s_db, tooLongUser, &user));
}

/**
 * @brief Vérifie la création et la recherche nominale ainsi que les longueurs maximales
 */
void test_db_user_create_and_find_nominal(void) {
    int64_t id = 0;
    TEST_ASSERT_EQUAL_INT(DB_OK, db_user_create(s_db, "bob", "$argon2id$hash_bob", &id));
    TEST_ASSERT_GREATER_THAN_INT64(0, id);

    db_user_t found;
    TEST_ASSERT_EQUAL_INT(DB_OK, db_user_find_by_username(s_db, "bob", &found));
    TEST_ASSERT_EQUAL_INT64(id, found.id);
    TEST_ASSERT_EQUAL_STRING("bob", found.username);
    TEST_ASSERT_EQUAL_STRING("$argon2id$hash_bob", found.password);
    TEST_ASSERT_EQUAL_UINT(19, strlen(found.createdAt));
    TEST_ASSERT_EQUAL_CHAR('-', found.createdAt[4]);
    TEST_ASSERT_EQUAL_CHAR('-', found.createdAt[7]);
    TEST_ASSERT_EQUAL_CHAR(' ', found.createdAt[10]);
    TEST_ASSERT_EQUAL_CHAR(':', found.createdAt[13]);
    TEST_ASSERT_EQUAL_CHAR(':', found.createdAt[16]);

    char maxUser[DB_USER_USERNAME_MAX + 1];
    char maxPass[DB_USER_PASSWORD_MAX + 1];
    memset(maxUser, 'u', DB_USER_USERNAME_MAX);
    maxUser[DB_USER_USERNAME_MAX] = '\0';
    memset(maxPass, 'h', DB_USER_PASSWORD_MAX);
    maxPass[DB_USER_PASSWORD_MAX] = '\0';

    TEST_ASSERT_EQUAL_INT(DB_OK, db_user_create(s_db, maxUser, maxPass, NULL));
    TEST_ASSERT_EQUAL_INT(DB_OK, db_user_find_by_username(s_db, maxUser, &found));
    TEST_ASSERT_EQUAL_STRING(maxUser, found.username);
    TEST_ASSERT_EQUAL_STRING(maxPass, found.password);
}

/**
 * @brief Vérifie qu'un doublon sur username retourne DB_ERR_CONFLICT
 */
void test_db_user_duplicate_conflict(void) {
    TEST_ASSERT_EQUAL_INT(DB_OK, db_user_create(s_db, "alice", "$argon2id$first", NULL));
    TEST_ASSERT_EQUAL_INT(DB_ERR_CONFLICT, db_user_create(s_db, "alice", "$argon2id$second", NULL));
}

/**
 * @brief Vérifie qu'un utilisateur absent retourne DB_ERR_NOT_FOUND et remet outUser à zéro
 */
void test_db_user_not_found(void) {
    db_user_t user;
    memset(&user, 0x55, sizeof(user));

    TEST_ASSERT_EQUAL_INT(DB_ERR_NOT_FOUND, db_user_find_by_username(s_db, "ghost", &user));
    TEST_ASSERT_EQUAL_INT64(0, user.id);
    TEST_ASSERT_EQUAL_STRING("", user.createdAt);
    TEST_ASSERT_EQUAL_STRING("", user.username);
    TEST_ASSERT_EQUAL_STRING("", user.password);
}

/**
 * @brief Vérifie qu'une tentative d'injection SQL est traitée littéralement
 */
void test_db_user_sql_injection_literal(void) {
    const char *malicious = "bob'; DROP TABLE users; --";
    int64_t id = 0;

    TEST_ASSERT_EQUAL_INT(DB_OK, db_user_create(s_db, malicious, "$argon2id$safe", &id));
    TEST_ASSERT_GREATER_THAN_INT64(0, id);

    db_user_t found;
    TEST_ASSERT_EQUAL_INT(DB_OK, db_user_find_by_username(s_db, malicious, &found));
    TEST_ASSERT_EQUAL_INT64(id, found.id);
    TEST_ASSERT_EQUAL_STRING(malicious, found.username);

    TEST_ASSERT_EQUAL_INT(DB_OK, db_user_create(s_db, "carol", "$argon2id$ok", NULL));
}

/**
 * @brief Vérifie la sûreté multi-thread de db_user sous verrouillage sem_t
 */
void test_db_user_multithread_concurrent_access(void) {
    pthread_t threads[CONCURRENT_THREADS];
    worker_arg_t args[CONCURRENT_THREADS];

    for (int i = 0; i < CONCURRENT_THREADS; i++) {
        args[i].db = s_db;
        args[i].threadIndex = i;
        args[i].uniqueOk = 0;
        args[i].raceErr = DB_ERR_QUERY;
        TEST_ASSERT_EQUAL_INT(0, pthread_create(&threads[i], NULL, concurrent_insert_worker, &args[i]));
    }

    int raceSuccess = 0;
    int raceConflict = 0;
    for (int i = 0; i < CONCURRENT_THREADS; i++) {
        TEST_ASSERT_EQUAL_INT(0, pthread_join(threads[i], NULL));
        TEST_ASSERT_EQUAL_INT(USERS_PER_THREAD, args[i].uniqueOk);
        if (args[i].raceErr == DB_OK) raceSuccess++;
        if (args[i].raceErr == DB_ERR_CONFLICT) raceConflict++;
    }

    TEST_ASSERT_EQUAL_INT(1, raceSuccess);
    TEST_ASSERT_EQUAL_INT(CONCURRENT_THREADS - 1, raceConflict);

    for (int t = 0; t < CONCURRENT_THREADS; t++) {
        for (int i = 0; i < USERS_PER_THREAD; i++) {
            char name[64];
            db_user_t found;
            snprintf(name, sizeof(name), "worker_%d_user_%d", t, i);
            TEST_ASSERT_EQUAL_INT(DB_OK, db_user_find_by_username(s_db, name, &found));
            TEST_ASSERT_EQUAL_STRING(name, found.username);
        }
    }
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_db_user_null_and_invalid_args);
    RUN_TEST(test_db_user_create_and_find_nominal);
    RUN_TEST(test_db_user_duplicate_conflict);
    RUN_TEST(test_db_user_not_found);
    RUN_TEST(test_db_user_sql_injection_literal);
    RUN_TEST(test_db_user_multithread_concurrent_access);

    return UNITY_END();
}
