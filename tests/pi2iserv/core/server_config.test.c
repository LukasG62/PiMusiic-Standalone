/**
 * @file server_config.test.c
 * @brief Tests unitaires pour le module server_config de Pi2iServ
 */

#include "unity.h"
#include "pi2iserv/core/server_config.h"

#include <stdint.h>
#include <string.h>

void setUp(void) {
}

void tearDown(void) {
}

/**
 * @brief Vérifie l'initialisation par défaut de server_config_t et la garde NULL
 */
void test_server_config_init_defaults(void) {
    server_config_t cfg = {0};
    server_config_init_defaults(&cfg);

    TEST_ASSERT_EQUAL_INT(SERVER_CONFIG_DEFAULT_THREAD_POOL, cfg.threadPoolSize);
    TEST_ASSERT_EQUAL_STRING(SERVER_CONFIG_DEFAULT_DB_PATH, cfg.database.path);
    TEST_ASSERT_EQUAL_STRING(SERVER_CONFIG_DEFAULT_MIGRATIONS_DIR, cfg.database.migrationsDir);
    TEST_ASSERT_EQUAL(SERVER_CONFIG_DEFAULT_AUTO_MIGRATE, cfg.database.autoMigrate);
    TEST_ASSERT_EQUAL_UINT32(SERVER_CONFIG_DEFAULT_SESSION_TTL, cfg.session.ttlSeconds);
    TEST_ASSERT_EQUAL_UINT(SERVER_CONFIG_DEFAULT_MAX_SESSIONS_PER_USER, cfg.session.maxSessionsPerUser);

    server_config_init_defaults(NULL);
}

/**
 * @brief Vérifie le parsing des sections [Application]/[App] avec défauts et surcharge valide
 */
void test_server_config_app_parser_nominal(void) {
    const char *iniDefault =
        "[Network]\n"
        "server_ip = 127.0.0.1\n"
        "server_port = 5000\n";

    config_common_t common;
    server_config_t appCfg;
    server_config_init_defaults(&appCfg);

    TEST_ASSERT_EQUAL_INT(CONFIG_SUCCESS,
                          config_parse_string(iniDefault, &common, &appCfg, server_config_app_parser));
    TEST_ASSERT_EQUAL_INT(SERVER_CONFIG_DEFAULT_THREAD_POOL, appCfg.threadPoolSize);
    TEST_ASSERT_EQUAL_STRING(SERVER_CONFIG_DEFAULT_DB_PATH, appCfg.database.path);
    TEST_ASSERT_EQUAL_STRING(SERVER_CONFIG_DEFAULT_MIGRATIONS_DIR, appCfg.database.migrationsDir);
    TEST_ASSERT_TRUE(appCfg.database.autoMigrate);
    TEST_ASSERT_EQUAL_UINT32(SERVER_CONFIG_DEFAULT_SESSION_TTL, appCfg.session.ttlSeconds);
    TEST_ASSERT_EQUAL_UINT(SERVER_CONFIG_DEFAULT_MAX_SESSIONS_PER_USER, appCfg.session.maxSessionsPerUser);

    const char *iniCustom =
        "[Network]\n"
        "server_ip = 127.0.0.1\n"
        "server_port = 5000\n"
        "[Application]\n"
        "thread_pool = 8\n";

    server_config_init_defaults(&appCfg);
    TEST_ASSERT_EQUAL_INT(CONFIG_SUCCESS,
                          config_parse_string(iniCustom, &common, &appCfg, server_config_app_parser));
    TEST_ASSERT_EQUAL_INT(8, appCfg.threadPoolSize);

    const char *iniAppAlias =
        "[Network]\n"
        "server_ip = 127.0.0.1\n"
        "server_port = 5000\n"
        "[App]\n"
        "thread_pool = 12\n";

    server_config_init_defaults(&appCfg);
    TEST_ASSERT_EQUAL_INT(CONFIG_SUCCESS,
                          config_parse_string(iniAppAlias, &common, &appCfg, server_config_app_parser));
    TEST_ASSERT_EQUAL_INT(12, appCfg.threadPoolSize);
}

/**
 * @brief Vérifie le parsing nominal de la section [Database] avec [Application]
 */
void test_server_config_database_nominal(void) {
    const char *ini =
        "[Network]\n"
        "server_ip = 127.0.0.1\n"
        "server_port = 5000\n"
        "[Application]\n"
        "thread_pool = 6\n"
        "[Database]\n"
        "path = /var/lib/pi2iserv/data.db\n"
        "migrations_dir = /opt/pi2iserv/migrations\n"
        "auto_migrate = false\n";

    config_common_t common;
    server_config_t appCfg;
    server_config_init_defaults(&appCfg);

    TEST_ASSERT_EQUAL_INT(CONFIG_SUCCESS,
                          config_parse_string(ini, &common, &appCfg, server_config_app_parser));
    TEST_ASSERT_EQUAL_INT(6, appCfg.threadPoolSize);
    TEST_ASSERT_EQUAL_STRING("/var/lib/pi2iserv/data.db", appCfg.database.path);
    TEST_ASSERT_EQUAL_STRING("/opt/pi2iserv/migrations", appCfg.database.migrationsDir);
    TEST_ASSERT_FALSE(appCfg.database.autoMigrate);

    server_config_init_defaults(&appCfg);
    server_config_app_parser("database", "PATH", "   /tmp/trimmed.db", &appCfg);
    server_config_app_parser("DATABASE", "MIGRATIONS_DIR", "\t/tmp/migs", &appCfg);
    server_config_app_parser("Database", "AUTO_MIGRATE", "  no", &appCfg);

    TEST_ASSERT_EQUAL_STRING("/tmp/trimmed.db", appCfg.database.path);
    TEST_ASSERT_EQUAL_STRING("/tmp/migs", appCfg.database.migrationsDir);
    TEST_ASSERT_FALSE(appCfg.database.autoMigrate);
}

/**
 * @brief Vérifie le parsing de toutes les représentations booléennes de auto_migrate
 */
void test_server_config_database_auto_migrate_booleans(void) {
    const char *falseValues[] = {"false", "FALSE", "False", "0", "no", "NO", "No", "  false"};
    const char *trueValues[] = {"true", "TRUE", "True", "1", "yes", "YES", "Yes", "  yes"};
    server_config_t appCfg;

    for (size_t i = 0; i < sizeof(falseValues) / sizeof(falseValues[0]); i++) {
        server_config_init_defaults(&appCfg);
        appCfg.database.autoMigrate = true;
        server_config_app_parser("Database", "auto_migrate", falseValues[i], &appCfg);
        TEST_ASSERT_FALSE(appCfg.database.autoMigrate);
    }

    for (size_t i = 0; i < sizeof(trueValues) / sizeof(trueValues[0]); i++) {
        server_config_init_defaults(&appCfg);
        appCfg.database.autoMigrate = false;
        server_config_app_parser("Database", "auto_migrate", trueValues[i], &appCfg);
        TEST_ASSERT_TRUE(appCfg.database.autoMigrate);
    }
}

/**
 * @brief Vérifie que les valeurs invalides, vides, tronquées ou NULL conservent la sûreté
 */
void test_server_config_app_parser_invalid_and_null(void) {
    config_common_t common;
    server_config_t appCfg;

    const char *invalidCases[] = {
        "[Network]\nserver_ip = 127.0.0.1\nserver_port = 5000\n[Application]\nthread_pool = 0\n",
        "[Network]\nserver_ip = 127.0.0.1\nserver_port = 5000\n[Application]\nthread_pool = -3\n",
        "[Network]\nserver_ip = 127.0.0.1\nserver_port = 5000\n[Application]\nthread_pool = abc\n",
        "[Network]\nserver_ip = 127.0.0.1\nserver_port = 5000\n[Application]\nthread_pool = 4abc\n",
        "[Network]\nserver_ip = 127.0.0.1\nserver_port = 5000\n[Application]\nthread_pool = \n"
    };

    for (size_t i = 0; i < sizeof(invalidCases) / sizeof(invalidCases[0]); i++) {
        server_config_init_defaults(&appCfg);
        TEST_ASSERT_EQUAL_INT(CONFIG_SUCCESS,
                              config_parse_string(invalidCases[i], &common, &appCfg, server_config_app_parser));
        TEST_ASSERT_EQUAL_INT(SERVER_CONFIG_DEFAULT_THREAD_POOL, appCfg.threadPoolSize);
    }

    const char *invalidDbIni =
        "[Network]\n"
        "server_ip = 127.0.0.1\n"
        "server_port = 5000\n"
        "[Database]\n"
        "path =    \n"
        "migrations_dir =\n"
        "auto_migrate = maybe\n"
        "unknown_key = ignored\n"
        "[OtherSection]\n"
        "path = /should/not/apply.db\n";

    server_config_init_defaults(&appCfg);
    TEST_ASSERT_EQUAL_INT(CONFIG_SUCCESS,
                          config_parse_string(invalidDbIni, &common, &appCfg, server_config_app_parser));
    TEST_ASSERT_EQUAL_STRING(SERVER_CONFIG_DEFAULT_DB_PATH, appCfg.database.path);
    TEST_ASSERT_EQUAL_STRING(SERVER_CONFIG_DEFAULT_MIGRATIONS_DIR, appCfg.database.migrationsDir);
    TEST_ASSERT_TRUE(appCfg.database.autoMigrate);

    const char *invalidBools[] = {"", "   ", "2", "-1", "maybe", "truee", "false0", "on", "off"};
    for (size_t i = 0; i < sizeof(invalidBools) / sizeof(invalidBools[0]); i++) {
        server_config_init_defaults(&appCfg);
        appCfg.database.autoMigrate = false;
        server_config_app_parser("Database", "auto_migrate", invalidBools[i], &appCfg);
        TEST_ASSERT_FALSE(appCfg.database.autoMigrate);

        appCfg.database.autoMigrate = true;
        server_config_app_parser("Database", "auto_migrate", invalidBools[i], &appCfg);
        TEST_ASSERT_TRUE(appCfg.database.autoMigrate);
    }

    server_config_init_defaults(&appCfg);
    server_config_app_parser(NULL, "thread_pool", "8", &appCfg);
    server_config_app_parser("Application", NULL, "8", &appCfg);
    server_config_app_parser("Application", "thread_pool", NULL, &appCfg);
    server_config_app_parser("Application", "thread_pool", "8", NULL);
    server_config_app_parser("Application", "unknown_key", "8", &appCfg);
    server_config_app_parser("Database", NULL, "/tmp/x.db", &appCfg);
    server_config_app_parser("Database", "path", NULL, &appCfg);
    server_config_app_parser("Database", "path", "/tmp/x.db", NULL);
    server_config_app_parser("Database", "path", "   ", &appCfg);
    server_config_app_parser("Database", "migrations_dir", "", &appCfg);
    TEST_ASSERT_EQUAL_INT(SERVER_CONFIG_DEFAULT_THREAD_POOL, appCfg.threadPoolSize);
    TEST_ASSERT_EQUAL_STRING(SERVER_CONFIG_DEFAULT_DB_PATH, appCfg.database.path);
    TEST_ASSERT_EQUAL_STRING(SERVER_CONFIG_DEFAULT_MIGRATIONS_DIR, appCfg.database.migrationsDir);
    TEST_ASSERT_TRUE(appCfg.database.autoMigrate);
    TEST_ASSERT_EQUAL_UINT32(SERVER_CONFIG_DEFAULT_SESSION_TTL, appCfg.session.ttlSeconds);
    TEST_ASSERT_EQUAL_UINT(SERVER_CONFIG_DEFAULT_MAX_SESSIONS_PER_USER, appCfg.session.maxSessionsPerUser);

    char longPath[SERVER_CONFIG_PATH_MAX + 32];
    memset(longPath, 'a', sizeof(longPath) - 1);
    longPath[sizeof(longPath) - 1] = '\0';

    server_config_init_defaults(&appCfg);
    server_config_app_parser("Database", "path", longPath, &appCfg);
    server_config_app_parser("Database", "migrations_dir", longPath, &appCfg);
    TEST_ASSERT_EQUAL_UINT(SERVER_CONFIG_PATH_MAX - 1, strlen(appCfg.database.path));
    TEST_ASSERT_EQUAL_UINT(SERVER_CONFIG_PATH_MAX - 1, strlen(appCfg.database.migrationsDir));
}

/**
 * @brief Vérifie le parsing nominal de la section [Session] et son insensibilité à la casse
 */
void test_server_config_session_nominal(void) {
    const char *ini =
        "[Network]\n"
        "server_ip = 127.0.0.1\n"
        "server_port = 5000\n"
        "[Session]\n"
        "ttl = 1800\n"
        "max_sessions_per_user = 3\n";

    config_common_t common;
    server_config_t appCfg;
    server_config_init_defaults(&appCfg);

    TEST_ASSERT_EQUAL_INT(CONFIG_SUCCESS,
                          config_parse_string(ini, &common, &appCfg, server_config_app_parser));
    TEST_ASSERT_EQUAL_UINT32(1800U, appCfg.session.ttlSeconds);
    TEST_ASSERT_EQUAL_UINT(3U, appCfg.session.maxSessionsPerUser);

    server_config_init_defaults(&appCfg);
    server_config_app_parser("session", "TTL", "  7200", &appCfg);
    server_config_app_parser("SESSION", "MAX_SESSIONS_PER_USER", "\t1", &appCfg);
    TEST_ASSERT_EQUAL_UINT32(7200U, appCfg.session.ttlSeconds);
    TEST_ASSERT_EQUAL_UINT(1U, appCfg.session.maxSessionsPerUser);

    server_config_app_parser("Session", "ttl", "1", &appCfg);
    TEST_ASSERT_EQUAL_UINT32(1U, appCfg.session.ttlSeconds);

    server_config_app_parser("Session", "ttl", "4294967295", &appCfg);
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, appCfg.session.ttlSeconds);
}

/**
 * @brief Vérifie le rejet silencieux des valeurs invalides dans [Session]
 */
void test_server_config_session_invalid_values(void) {
    const char *invalidTtls[] = {
        "0", "-1", "-100", "+60", "", "   ", "abc", "10ms", "3600 ",
        "4294967296", "99999999999999999999999999999"
    };
    const char *invalidMaxSessions[] = {
        "0", "-1", "-100", "+5", "", "   ", "abc", "5x", "5 ",
        "99999999999999999999999999999"
    };

    server_config_t appCfg;
    for (size_t i = 0; i < sizeof(invalidTtls) / sizeof(invalidTtls[0]); i++) {
        server_config_init_defaults(&appCfg);
        server_config_app_parser("Session", "ttl", invalidTtls[i], &appCfg);
        TEST_ASSERT_EQUAL_UINT32(SERVER_CONFIG_DEFAULT_SESSION_TTL, appCfg.session.ttlSeconds);

        appCfg.session.ttlSeconds = 900U;
        server_config_app_parser("Session", "ttl", invalidTtls[i], &appCfg);
        TEST_ASSERT_EQUAL_UINT32(900U, appCfg.session.ttlSeconds);
    }

    for (size_t i = 0; i < sizeof(invalidMaxSessions) / sizeof(invalidMaxSessions[0]); i++) {
        server_config_init_defaults(&appCfg);
        server_config_app_parser("Session", "max_sessions_per_user", invalidMaxSessions[i], &appCfg);
        TEST_ASSERT_EQUAL_UINT(SERVER_CONFIG_DEFAULT_MAX_SESSIONS_PER_USER, appCfg.session.maxSessionsPerUser);

        appCfg.session.maxSessionsPerUser = 2U;
        server_config_app_parser("Session", "max_sessions_per_user", invalidMaxSessions[i], &appCfg);
        TEST_ASSERT_EQUAL_UINT(2U, appCfg.session.maxSessionsPerUser);
    }

    const char *invalidSessionIni =
        "[Network]\n"
        "server_ip = 127.0.0.1\n"
        "server_port = 5000\n"
        "[Session]\n"
        "ttl = -1\n"
        "max_sessions_per_user = 0\n"
        "unknown_key = 42\n"
        "[OtherSection]\n"
        "ttl = 99\n"
        "max_sessions_per_user = 99\n";

    config_common_t common;
    server_config_init_defaults(&appCfg);
    TEST_ASSERT_EQUAL_INT(CONFIG_SUCCESS,
                          config_parse_string(invalidSessionIni, &common, &appCfg, server_config_app_parser));
    TEST_ASSERT_EQUAL_UINT32(SERVER_CONFIG_DEFAULT_SESSION_TTL, appCfg.session.ttlSeconds);
    TEST_ASSERT_EQUAL_UINT(SERVER_CONFIG_DEFAULT_MAX_SESSIONS_PER_USER, appCfg.session.maxSessionsPerUser);

    server_config_app_parser("Session", NULL, "120", &appCfg);
    server_config_app_parser("Session", "ttl", NULL, &appCfg);
    server_config_app_parser("Session", "ttl", "120", NULL);
    server_config_app_parser("Session", "max_sessions_per_user", NULL, &appCfg);
    server_config_app_parser("Session", "max_sessions_per_user", "2", NULL);
    TEST_ASSERT_EQUAL_UINT32(SERVER_CONFIG_DEFAULT_SESSION_TTL, appCfg.session.ttlSeconds);
    TEST_ASSERT_EQUAL_UINT(SERVER_CONFIG_DEFAULT_MAX_SESSIONS_PER_USER, appCfg.session.maxSessionsPerUser);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_server_config_init_defaults);
    RUN_TEST(test_server_config_app_parser_nominal);
    RUN_TEST(test_server_config_database_nominal);
    RUN_TEST(test_server_config_database_auto_migrate_booleans);
    RUN_TEST(test_server_config_app_parser_invalid_and_null);
    RUN_TEST(test_server_config_session_nominal);
    RUN_TEST(test_server_config_session_invalid_values);

    return UNITY_END();
}
