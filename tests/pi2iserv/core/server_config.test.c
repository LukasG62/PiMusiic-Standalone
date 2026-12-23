/**
 * @file server_config.test.c
 * @brief Tests unitaires pour le module server_config de Pi2iServ.
 */

#include "unity.h"
#include "pi2iserv/core/server_config.h"
#include <string.h>

void setUp(void) {
}

void tearDown(void) {
}

/**
 * @brief Vérifie l'initialisation par défaut de server_config_t et la garde NULL.
 */
void test_server_config_init_defaults(void) {
    server_config_t cfg = {0};
    server_config_init_defaults(&cfg);
    TEST_ASSERT_EQUAL_INT(SERVER_CONFIG_DEFAULT_THREAD_POOL, cfg.threadPoolSize);

    server_config_init_defaults(NULL);
}

/**
 * @brief Vérifie le parsing de la section [Application] avec valeur par défaut et surcharge valide.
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
}

/**
 * @brief Vérifie que les valeurs invalides ou NULL pour thread_pool conservent la valeur par défaut.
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

    server_config_init_defaults(&appCfg);
    server_config_app_parser(NULL, "8", &appCfg);
    server_config_app_parser("thread_pool", NULL, &appCfg);
    server_config_app_parser("thread_pool", "8", NULL);
    server_config_app_parser("unknown_key", "8", &appCfg);
    TEST_ASSERT_EQUAL_INT(SERVER_CONFIG_DEFAULT_THREAD_POOL, appCfg.threadPoolSize);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_server_config_init_defaults);
    RUN_TEST(test_server_config_app_parser_nominal);
    RUN_TEST(test_server_config_app_parser_invalid_and_null);

    return UNITY_END();
}
