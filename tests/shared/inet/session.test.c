/**
 * @file session.test.c
 * @brief Tests unitaires pour le module réseau session (TCP et UDP)
 */

#include "unity.h"
#include "shared/inet/session.h"
#include <stdlib.h>
#include <string.h>

void setUp(void) {
    /* Aucun fichier temporaire à initialiser */
}

void tearDown(void) {
    /* Aucun nettoyage global requis */
}

/**
 * @brief Vérifie que inet_strerror retourne une chaîne valide non vide pour tous les codes d'erreur
 */
void test_session_strerror_all_codes(void) {
    const inet_err_t codes[] = {
        INET_OK,
        INET_ERR_INVALID_ARG,
        INET_ERR_ALLOC,
        INET_ERR_SOCKET,
        INET_ERR_BIND,
        INET_ERR_LISTEN,
        INET_ERR_CONNECT,
        INET_ERR_ACCEPT,
        INET_ERR_CLOSED,
        INET_ERR_IO,
        INET_ERR_MODE,
        INET_ERR_TOO_LARGE,
        (inet_err_t)-999
    };

    for (size_t i = 0; i < sizeof(codes) / sizeof(codes[0]); i++) {
        const char *msg = inet_strerror(codes[i]);
        TEST_ASSERT_NOT_NULL(msg);
        TEST_ASSERT_GREATER_THAN_UINT(0, strlen(msg));
    }
}

/**
 * @brief Teste les gardes NULL, les arguments invalides et les adresses IPv4 malformées
 */
void test_session_null_and_invalid_args(void) {
    session_t *session = (session_t *)0x1;
    session_t dummySession;
    memset(&dummySession, 0, sizeof(dummySession));
    dummySession.fd = -1;
    dummySession.mode = SESSION_MODE_TCP;

    /* session_listen : pointeurs NULL, backlog <= 0 et IP invalides */
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, session_listen(NULL, 8080, 5, &session));
    TEST_ASSERT_NULL(session);
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, session_listen("127.0.0.1", 8080, 5, NULL));
    session = (session_t *)0x1;
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, session_listen("127.0.0.1", 8080, 0, &session));
    TEST_ASSERT_NULL(session);
    session = (session_t *)0x1;
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, session_listen("127.0.0.1", 8080, -3, &session));
    TEST_ASSERT_NULL(session);
    session = (session_t *)0x1;
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, session_listen("999.999.999.999", 0, 5, &session));
    TEST_ASSERT_NULL(session);
    session = (session_t *)0x1;
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, session_listen("not_an_ip", 0, 5, &session));
    TEST_ASSERT_NULL(session);

    /* session_accept : pointeurs NULL et fd invalide */
    session = (session_t *)0x1;
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, session_accept(NULL, &session));
    TEST_ASSERT_NULL(session);
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, session_accept(&dummySession, NULL));
    session = (session_t *)0x1;
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, session_accept(&dummySession, &session));
    TEST_ASSERT_NULL(session);

    /* session_connect : pointeurs NULL et IP invalides */
    session = (session_t *)0x1;
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, session_connect(NULL, 8080, &session));
    TEST_ASSERT_NULL(session);
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, session_connect("127.0.0.1", 8080, NULL));
    session = (session_t *)0x1;
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, session_connect("999.999.999.999", 8080, &session));
    TEST_ASSERT_NULL(session);
    session = (session_t *)0x1;
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, session_connect("not_an_ip", 8080, &session));
    TEST_ASSERT_NULL(session);

    /* session_create_udp : outSession NULL et bindIp invalides */
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, session_create_udp("127.0.0.1", 0, NULL));
    session = (session_t *)0x1;
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, session_create_udp("999.999.999.999", 0, &session));
    TEST_ASSERT_NULL(session);
    session = (session_t *)0x1;
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, session_create_udp("not_an_ip", 0, &session));
    TEST_ASSERT_NULL(session);

    /* session_set_peer : pointeurs NULL et IP invalides */
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, session_set_peer(NULL, "127.0.0.1", 8080));
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, session_set_peer(&dummySession, NULL, 8080));
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, session_set_peer(&dummySession, "999.999.999.999", 8080));
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, session_set_peer(&dummySession, "not_an_ip", 8080));

    /* session_destroy(NULL) ne doit pas planter */
    session_destroy(NULL);
}

/**
 * @brief Teste le cycle complet TCP en loopback avec port éphémère (listen -> connect -> accept)
 */
void test_session_tcp_loopback_lifecycle(void) {
    session_t *server = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;

    /* Démarrage du serveur sur port éphémère 0 */
    TEST_ASSERT_EQUAL_INT(INET_OK, session_listen("127.0.0.1", 0, 5, &server));
    TEST_ASSERT_NOT_NULL(server);
    TEST_ASSERT_GREATER_OR_EQUAL_INT(0, server->fd);
    TEST_ASSERT_EQUAL_INT(SESSION_MODE_TCP, server->mode);
    TEST_ASSERT_EQUAL_STRING("127.0.0.1", server->localIp);
    TEST_ASSERT_GREATER_THAN_UINT16(0, server->localPort);
    TEST_ASSERT_FALSE(server->hasPeer);
    TEST_ASSERT_EQUAL_UINT16(0, server->peerPort);
    TEST_ASSERT_EQUAL_STRING("", server->peerIp);

    /* Connexion du client au port éphémère du serveur */
    TEST_ASSERT_EQUAL_INT(INET_OK, session_connect("127.0.0.1", server->localPort, &client));
    TEST_ASSERT_NOT_NULL(client);
    TEST_ASSERT_GREATER_OR_EQUAL_INT(0, client->fd);
    TEST_ASSERT_EQUAL_INT(SESSION_MODE_TCP, client->mode);
    TEST_ASSERT_EQUAL_STRING("127.0.0.1", client->localIp);
    TEST_ASSERT_GREATER_THAN_UINT16(0, client->localPort);
    TEST_ASSERT_TRUE(client->hasPeer);
    TEST_ASSERT_EQUAL_STRING("127.0.0.1", client->peerIp);
    TEST_ASSERT_EQUAL_UINT16(server->localPort, client->peerPort);

    /* Acceptation côté serveur */
    TEST_ASSERT_EQUAL_INT(INET_OK, session_accept(server, &accepted));
    TEST_ASSERT_NOT_NULL(accepted);
    TEST_ASSERT_GREATER_OR_EQUAL_INT(0, accepted->fd);
    TEST_ASSERT_EQUAL_INT(SESSION_MODE_TCP, accepted->mode);
    TEST_ASSERT_EQUAL_STRING("127.0.0.1", accepted->localIp);
    TEST_ASSERT_EQUAL_UINT16(server->localPort, accepted->localPort);
    TEST_ASSERT_TRUE(accepted->hasPeer);
    TEST_ASSERT_EQUAL_STRING("127.0.0.1", accepted->peerIp);
    TEST_ASSERT_EQUAL_UINT16(client->localPort, accepted->peerPort);

    session_destroy(accepted);
    session_destroy(client);
    session_destroy(server);
}

/**
 * @brief Teste la création de sessions UDP (avec et sans bind) et la configuration du pair via session_set_peer
 */
void test_session_udp_lifecycle_and_set_peer(void) {
    session_t *udpBound = NULL;
    session_t *udpUnbound = NULL;

    /* Session UDP avec bind sur port éphémère 0 */
    TEST_ASSERT_EQUAL_INT(INET_OK, session_create_udp("127.0.0.1", 0, &udpBound));
    TEST_ASSERT_NOT_NULL(udpBound);
    TEST_ASSERT_GREATER_OR_EQUAL_INT(0, udpBound->fd);
    TEST_ASSERT_EQUAL_INT(SESSION_MODE_UDP, udpBound->mode);
    TEST_ASSERT_EQUAL_STRING("127.0.0.1", udpBound->localIp);
    TEST_ASSERT_GREATER_THAN_UINT16(0, udpBound->localPort);
    TEST_ASSERT_FALSE(udpBound->hasPeer);
    TEST_ASSERT_EQUAL_UINT16(0, udpBound->peerPort);
    TEST_ASSERT_EQUAL_STRING("", udpBound->peerIp);

    /* Session UDP sans bind (bindIp == NULL) */
    TEST_ASSERT_EQUAL_INT(INET_OK, session_create_udp(NULL, 0, &udpUnbound));
    TEST_ASSERT_NOT_NULL(udpUnbound);
    TEST_ASSERT_GREATER_OR_EQUAL_INT(0, udpUnbound->fd);
    TEST_ASSERT_EQUAL_INT(SESSION_MODE_UDP, udpUnbound->mode);
    TEST_ASSERT_EQUAL_STRING("0.0.0.0", udpUnbound->localIp);
    TEST_ASSERT_EQUAL_UINT16(0, udpUnbound->localPort);
    TEST_ASSERT_FALSE(udpUnbound->hasPeer);

    /* Configuration du pair distant sur la session UDP */
    TEST_ASSERT_EQUAL_INT(INET_OK, session_set_peer(udpUnbound, "127.0.0.1", udpBound->localPort));
    TEST_ASSERT_TRUE(udpUnbound->hasPeer);
    TEST_ASSERT_EQUAL_STRING("127.0.0.1", udpUnbound->peerIp);
    TEST_ASSERT_EQUAL_UINT16(udpBound->localPort, udpUnbound->peerPort);

    /* Mise à jour du port avec auto-référence de peerIp */
    TEST_ASSERT_EQUAL_INT(INET_OK, session_set_peer(udpUnbound, udpUnbound->peerIp, 54321));
    TEST_ASSERT_TRUE(udpUnbound->hasPeer);
    TEST_ASSERT_EQUAL_STRING("127.0.0.1", udpUnbound->peerIp);
    TEST_ASSERT_EQUAL_UINT16(54321, udpUnbound->peerPort);

    session_destroy(udpUnbound);
    session_destroy(udpBound);
}

/**
 * @brief Vérifie que session_accept sur une session UDP retourne INET_ERR_MODE
 */
void test_session_accept_on_udp_returns_err_mode(void) {
    session_t *udp = NULL;
    session_t *client = (session_t *)0x1;

    TEST_ASSERT_EQUAL_INT(INET_OK, session_create_udp("127.0.0.1", 0, &udp));
    TEST_ASSERT_NOT_NULL(udp);

    TEST_ASSERT_EQUAL_INT(INET_ERR_MODE, session_accept(udp, &client));
    TEST_ASSERT_NULL(client);

    session_destroy(udp);
}

/**
 * @brief Vérifie que session_connect échoue proprement avec INET_ERR_CONNECT sur un port fermé
 */
void test_session_connect_on_closed_port_fails(void) {
    session_t *server = NULL;
    session_t *client = (session_t *)0x1;

    /* Réservation puis fermeture immédiate d'un port éphémère */
    TEST_ASSERT_EQUAL_INT(INET_OK, session_listen("127.0.0.1", 0, 1, &server));
    uint16_t closedPort = server->localPort;
    session_destroy(server);

    TEST_ASSERT_EQUAL_INT(INET_ERR_CONNECT, session_connect("127.0.0.1", closedPort, &client));
    TEST_ASSERT_NULL(client);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_session_strerror_all_codes);
    RUN_TEST(test_session_null_and_invalid_args);
    RUN_TEST(test_session_tcp_loopback_lifecycle);
    RUN_TEST(test_session_udp_lifecycle_and_set_peer);
    RUN_TEST(test_session_accept_on_udp_returns_err_mode);
    RUN_TEST(test_session_connect_on_closed_port_fails);

    return UNITY_END();
}
