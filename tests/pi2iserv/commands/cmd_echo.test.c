/**
 * @file cmd_echo.test.c
 * @brief Tests unitaires pour la commande cmd_echo de Pi2iServ.
 */

#include "unity.h"
#include "pi2iserv/commands/cmd_echo.h"
#include "shared/core/std_logger.h"
#include "shared/inet/data.h"
#include "shared/inet/session.h"

#include <stdint.h>
#include <string.h>
#include <sys/socket.h>

logger_t appLogger = {0};

void setUp(void) {
    memset(&appLogger, 0, sizeof(appLogger));
}

void tearDown(void) {
    memset(&appLogger, 0, sizeof(appLogger));
}

/**
 * @brief Vérifie la garde NULL de cmd_echo_handle_client.
 */
void test_cmd_echo_null_safety(void) {
    cmd_echo_handle_client(NULL, NULL);
}

/**
 * @brief Vérifie l'écho binaire contenant des octets 0x00 après shutdown SHUT_WR.
 */
void test_cmd_echo_binary_with_null_bytes(void) {
    session_t *listener = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;

    TEST_ASSERT_EQUAL_INT(INET_OK, session_listen("127.0.0.1", 0, 2, &listener));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_connect("127.0.0.1", listener->localPort, &client));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_accept(listener, &accepted));

    const uint8_t payload[] = {0x00, 0x11, 0x00, 0xFF, 0x7F, 0x00, 0x42};
    TEST_ASSERT_EQUAL_INT(INET_OK, data_send(client, payload, sizeof(payload)));
    TEST_ASSERT_EQUAL_INT(0, shutdown(client->fd, SHUT_WR));

    cmd_echo_handle_client(accepted, NULL);
    session_destroy(accepted);

    uint8_t rx[sizeof(payload)] = {0};
    uint8_t extra = 0;
    size_t received = 0;
    TEST_ASSERT_EQUAL_INT(INET_OK, data_recv(client, rx, sizeof(rx), &received));
    TEST_ASSERT_EQUAL_UINT(sizeof(payload), received);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, rx, sizeof(payload));
    TEST_ASSERT_EQUAL_INT(INET_ERR_CLOSED, data_recv(client, &extra, 1, &received));

    session_destroy(client);
    session_destroy(listener);
}

/**
 * @brief Vérifie qu'une connexion vide fermée immédiatement n'envoie aucun octet.
 */
void test_cmd_echo_empty_connection(void) {
    session_t *listener = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;

    TEST_ASSERT_EQUAL_INT(INET_OK, session_listen("127.0.0.1", 0, 2, &listener));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_connect("127.0.0.1", listener->localPort, &client));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_accept(listener, &accepted));

    TEST_ASSERT_EQUAL_INT(0, shutdown(client->fd, SHUT_WR));
    cmd_echo_handle_client(accepted, NULL);
    session_destroy(accepted);

    uint8_t byte = 0xAA;
    size_t received = 99;
    TEST_ASSERT_EQUAL_INT(INET_ERR_CLOSED, data_recv(client, &byte, 1, &received));
    TEST_ASSERT_EQUAL_UINT(0, received);

    session_destroy(client);
    session_destroy(listener);
}

/**
 * @brief Vérifie l'écho d'un message remplissant exactement CMD_ECHO_BUFFER_SIZE octets.
 */
void test_cmd_echo_full_buffer(void) {
    session_t *listener = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;

    TEST_ASSERT_EQUAL_INT(INET_OK, session_listen("127.0.0.1", 0, 2, &listener));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_connect("127.0.0.1", listener->localPort, &client));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_accept(listener, &accepted));

    uint8_t tx[CMD_ECHO_BUFFER_SIZE];
    uint8_t rx[CMD_ECHO_BUFFER_SIZE];
    for (size_t i = 0; i < CMD_ECHO_BUFFER_SIZE; i++) {
        tx[i] = (uint8_t)(i % 256);
    }
    memset(rx, 0, sizeof(rx));

    TEST_ASSERT_EQUAL_INT(INET_OK, data_send(client, tx, sizeof(tx)));
    cmd_echo_handle_client(accepted, NULL);
    session_destroy(accepted);

    size_t received = 0;
    TEST_ASSERT_EQUAL_INT(INET_OK, data_recv(client, rx, sizeof(rx), &received));
    TEST_ASSERT_EQUAL_UINT(sizeof(tx), received);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(tx, rx, sizeof(tx));

    session_destroy(client);
    session_destroy(listener);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_cmd_echo_null_safety);
    RUN_TEST(test_cmd_echo_binary_with_null_bytes);
    RUN_TEST(test_cmd_echo_empty_connection);
    RUN_TEST(test_cmd_echo_full_buffer);

    return UNITY_END();
}
