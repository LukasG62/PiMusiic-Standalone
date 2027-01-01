/**
 * @file std_logger.test.c
 * @brief Tests unitaires pour le module std_logger.
 */

#include "unity.h"
#include "shared/core/std_logger.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

logger_t appLogger = {0};

static int savedStdout = -1;
static int pipeFds[2] = {-1, -1};

/**
 * @brief Redirige stdout vers un pipe pour capturer la sortie.
 */
static void begin_stdout_capture(void) {
    fflush(stdout);
    savedStdout = dup(STDOUT_FILENO);
    if (pipe(pipeFds) == 0) {
        dup2(pipeFds[1], STDOUT_FILENO);
        close(pipeFds[1]);
        pipeFds[1] = -1;
    }
}

/**
 * @brief Restaure stdout et lit le contenu capturé dans le pipe.
 */
static void end_stdout_capture(char *buffer, size_t max_len) {
    fflush(stdout);
    if (savedStdout >= 0) {
        dup2(savedStdout, STDOUT_FILENO);
        close(savedStdout);
        savedStdout = -1;
    }
    buffer[0] = '\0';
    if (pipeFds[0] >= 0) {
        ssize_t n = read(pipeFds[0], buffer, max_len - 1);
        if (n > 0) {
            buffer[n] = '\0';
        }
        close(pipeFds[0]);
        pipeFds[0] = -1;
    }
}

void setUp(void) {
    memset(&appLogger, 0, sizeof(appLogger));
}

void tearDown(void) {
    if (savedStdout >= 0) {
        dup2(savedStdout, STDOUT_FILENO);
        close(savedStdout);
        savedStdout = -1;
    }
    if (pipeFds[0] >= 0) {
        close(pipeFds[0]);
        pipeFds[0] = -1;
    }
    if (pipeFds[1] >= 0) {
        close(pipeFds[1]);
        pipeFds[1] = -1;
    }
    memset(&appLogger, 0, sizeof(appLogger));
}

/**
 * @brief Vérifie que std_log_callback écrit sur stdout au format "[%Y-%m-%d %H:%M:%S][LEVEL][MODULE] func: message\n".
 */
void test_std_log_callback_formatting(void) {
    std_log_data_t *data = malloc(sizeof(std_log_data_t));
    TEST_ASSERT_NOT_NULL(data);
    data->module = "WORKER";
    data->func = "handle_client";
    data->message = strdup("Client connecté");
    TEST_ASSERT_NOT_NULL(data->message);

    char captured[512];
    begin_stdout_capture();
    std_log_callback(LOG_LEVEL_INFO, data);
    end_stdout_capture(captured, sizeof(captured));

    int year, month, day, hour, min, sec;
    int parsed = sscanf(captured, "[%4d-%2d-%2d %2d:%2d:%2d]", &year, &month, &day, &hour, &min, &sec);

    TEST_ASSERT_EQUAL_INT(6, parsed);
    TEST_ASSERT_TRUE(year >= 2024);
    TEST_ASSERT_TRUE(month >= 1 && month <= 12);
    TEST_ASSERT_NOT_NULL(strstr(captured, "][INFO][WORKER] handle_client: Client connecté\n"));
}

/**
 * @brief Vérifie que std_log_callback et std_log_send gèrent correctement les pointeurs NULL et ne provoquent pas de crash.
 */
void test_std_log_null_safety(void) {
    char captured[256];
    begin_stdout_capture();

    std_log_callback(LOG_LEVEL_INFO, NULL);
    std_log_send(LOG_LEVEL_INFO, "MAIN", "main", "Logger non initialisé");

    logger_init(&appLogger, LOG_LEVEL_DEBUG, std_log_callback);
    std_log_send(LOG_LEVEL_INFO, "MAIN", "main", NULL);
    logger_destroy(&appLogger);

    end_stdout_capture(captured, sizeof(captured));
    TEST_ASSERT_EQUAL_STRING("", captured);
}

/**
 * @brief Vérifie l'intégration asynchrone de std_log_send et des macros LOG_*_ASYNC sur stdout.
 */
void test_std_log_send_integration(void) {
    char captured[512];
    begin_stdout_capture();

    logger_init(&appLogger, LOG_LEVEL_DEBUG, std_log_callback);
    std_log_send(LOG_LEVEL_WARNING, LOG_MOD_INET, "session_accept", "Port %u occupé", 4242);
    LOG_ERROR_ASYNC(LOG_MOD_MAIN, "Erreur critique %d", -1);
    logger_destroy(&appLogger);

    end_stdout_capture(captured, sizeof(captured));

    TEST_ASSERT_NOT_NULL(strstr(captured, "][WARNING][INET] session_accept: Port 4242 occupé\n"));
    TEST_ASSERT_NOT_NULL(strstr(captured, "][ERROR][MAIN] test_std_log_send_integration: Erreur critique -1\n"));
}

/**
 * @brief Vérifie le filtrage par niveau de log sur std_log_send.
 */
void test_std_log_send_level_filtering(void) {
    char captured[256];
    begin_stdout_capture();

    logger_init(&appLogger, LOG_LEVEL_ERROR, std_log_callback);
    std_log_send(LOG_LEVEL_DEBUG, LOG_MOD_WORKER, "loop", "Debug ignoré");
    std_log_send(LOG_LEVEL_INFO, LOG_MOD_MAIN, "init", "Info ignorée");
    logger_destroy(&appLogger);

    end_stdout_capture(captured, sizeof(captured));
    TEST_ASSERT_EQUAL_STRING("", captured);
}

/**
 * @brief Vérifie std_logger_init avec NULL puis avec un logger valide.
 */
void test_std_logger_init(void) {
    TEST_ASSERT_FALSE(std_logger_init(NULL, LOG_LEVEL_INFO));

    TEST_ASSERT_TRUE(std_logger_init(&appLogger, LOG_LEVEL_WARNING));
    TEST_ASSERT_EQUAL_INT(LOG_LEVEL_WARNING, appLogger.currentLogLevel);
    logger_destroy(&appLogger);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_std_logger_init);
    RUN_TEST(test_std_log_callback_formatting);
    RUN_TEST(test_std_log_null_safety);
    RUN_TEST(test_std_log_send_integration);
    RUN_TEST(test_std_log_send_level_filtering);

    return UNITY_END();
}
