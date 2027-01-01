/**
 * @file file_logger.test.c
 * @brief Tests unitaires pour le module file_logger.
 */

#include "unity.h"
#include "shared/core/file_logger.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEST_LOG_FILE "/tmp/test_pimusiic_file_logger.log"

logger_t appLogger = {0};

static void read_file_content(const char *filepath, char *buffer, size_t max_len) {
    buffer[0] = '\0';
    FILE *f = fopen(filepath, "r");
    if (f) {
        size_t read_size = fread(buffer, 1, max_len - 1, f);
        buffer[read_size] = '\0';
        fclose(f);
    }
}

void setUp(void) {
    remove(TEST_LOG_FILE);
    memset(&appLogger, 0, sizeof(appLogger));
}

void tearDown(void) {
    remove(TEST_LOG_FILE);
    memset(&appLogger, 0, sizeof(appLogger));
}

/**
 * @brief Vérifie que file_logger_init valide correctement ses paramètres et initialise le logger.
 */
void test_file_logger_init_validation(void) {
    TEST_ASSERT_FALSE(file_logger_init(NULL, LOG_LEVEL_INFO, TEST_LOG_FILE));
    TEST_ASSERT_FALSE(file_logger_init(&appLogger, LOG_LEVEL_INFO, NULL));
    TEST_ASSERT_FALSE(file_logger_init(&appLogger, LOG_LEVEL_INFO, ""));

    TEST_ASSERT_TRUE(file_logger_init(&appLogger, LOG_LEVEL_DEBUG, TEST_LOG_FILE));
    logger_destroy(&appLogger);
}

/**
 * @brief Vérifie que file_log_callback écrit dans le fichier configuré avec le format attendu.
 */
void test_file_log_callback_formatting(void) {
    TEST_ASSERT_TRUE(file_logger_init(&appLogger, LOG_LEVEL_DEBUG, TEST_LOG_FILE));
    logger_destroy(&appLogger);

    file_log_data_t *data = malloc(sizeof(file_log_data_t));
    TEST_ASSERT_NOT_NULL(data);
    data->module = "TEST_MOD";
    data->func = "test_func";
    data->message = strdup("Ceci est un test unitaire");
    TEST_ASSERT_NOT_NULL(data->message);

    file_log_callback(LOG_LEVEL_WARNING, data);

    char file_content[512];
    read_file_content(TEST_LOG_FILE, file_content, sizeof(file_content));

    int year, month, day, hour, min, sec;
    int parsed = sscanf(file_content, "[%4d-%2d-%2d %2d:%2d:%2d]", &year, &month, &day, &hour, &min, &sec);

    TEST_ASSERT_EQUAL_INT(6, parsed);
    TEST_ASSERT_TRUE(year >= 2024);
    TEST_ASSERT_TRUE(month >= 1 && month <= 12);
    TEST_ASSERT_NOT_NULL(strstr(file_content, "][WARNING][TEST_MOD] test_func: Ceci est un test unitaire\n"));
}

/**
 * @brief Vérifie que file_log_callback et file_log_send gèrent correctement les pointeurs NULL et ne provoquent pas de crash.
 */
void test_file_log_null_safety(void) {
    file_log_callback(LOG_LEVEL_INFO, NULL);
    file_log_send(LOG_LEVEL_INFO, "MOD", "func", "non initialise");

    TEST_ASSERT_TRUE(file_logger_init(&appLogger, LOG_LEVEL_DEBUG, TEST_LOG_FILE));
    file_log_send(LOG_LEVEL_INFO, "MOD", "func", NULL);
    logger_destroy(&appLogger);

    FILE *f = fopen(TEST_LOG_FILE, "r");
    TEST_ASSERT_NULL(f);
}

/**
 * @brief Vérifie l'intégration asynchrone complète de file_log_send et des macros LOG_*_ASYNC.
 */
void test_file_log_send_integration(void) {
    TEST_ASSERT_TRUE(file_logger_init(&appLogger, LOG_LEVEL_DEBUG, TEST_LOG_FILE));

    file_log_send(LOG_LEVEL_ERROR, "NETWORK", "connect_server",
                  "Échec de connexion au port %d (timeout: %.1f s)", 8080, 5.5);
    LOG_INFO_ASYNC(LOG_MOD_MAIN, "Initialisation terminée");

    logger_destroy(&appLogger);

    char file_content[512];
    read_file_content(TEST_LOG_FILE, file_content, sizeof(file_content));

    TEST_ASSERT_NOT_NULL(strstr(file_content, "][ERROR][NETWORK] connect_server: Échec de connexion au port 8080 (timeout: 5.5 s)\n"));
    TEST_ASSERT_NOT_NULL(strstr(file_content, "][INFO][MAIN] test_file_log_send_integration: Initialisation terminée\n"));
}

/**
 * @brief Vérifie qu'un message de niveau inférieur à currentLogLevel est filtré.
 */
void test_file_log_send_level_filtering(void) {
    TEST_ASSERT_TRUE(file_logger_init(&appLogger, LOG_LEVEL_ERROR, TEST_LOG_FILE));

    file_log_send(LOG_LEVEL_INFO, "UI", "draw", "Redessine l'écran");
    LOG_WARNING_ASYNC(LOG_MOD_UI, "Avertissement ignoré");

    logger_destroy(&appLogger);

    FILE *f = fopen(TEST_LOG_FILE, "r");
    TEST_ASSERT_NULL(f);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_file_logger_init_validation);
    RUN_TEST(test_file_log_callback_formatting);
    RUN_TEST(test_file_log_null_safety);
    RUN_TEST(test_file_log_send_integration);
    RUN_TEST(test_file_log_send_level_filtering);

    return UNITY_END();
}
