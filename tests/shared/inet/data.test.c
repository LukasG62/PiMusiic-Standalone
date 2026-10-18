/**
 * @file data.test.c
 * @brief Tests unitaires pour le module réseau data (transport binaire-safe TCP et UDP)
 */

#include "unity.h"
#include "shared/inet/data.h"
#include "shared/inet/session.h"
#include <stdlib.h>
#include <string.h>

void setUp(void) {
}

void tearDown(void) {
}

/**
 * @brief Teste les gardes NULL, les tailles hors limites et les incompatibilités de mode
 */
void test_data_null_and_mode_errors(void) {
    uint8_t buf[16] = {0};
    size_t received = 99;

    session_t invalidFdSession;
    memset(&invalidFdSession, 0, sizeof(invalidFdSession));
    invalidFdSession.fd = -1;
    invalidFdSession.mode = SESSION_MODE_TCP;

    /* Gardes NULL et fd < 0 sur data_send et data_recv */
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, data_send(NULL, buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, data_send(&invalidFdSession, buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, data_recv(NULL, buf, sizeof(buf), &received));
    TEST_ASSERT_EQUAL_UINT(0, received);
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, data_recv(&invalidFdSession, buf, sizeof(buf), &received));

    /* Gardes NULL sur data_sendto et data_recvfrom */
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, data_sendto(NULL, buf, sizeof(buf), "127.0.0.1", 8080));
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, data_recvfrom(NULL, buf, sizeof(buf), &received, NULL, 0, NULL));

    /* Création d'une paire TCP et d'une session UDP pour tester les erreurs de mode et d'arguments */
    session_t *server = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;
    session_t *udp = NULL;

    TEST_ASSERT_EQUAL_INT(INET_OK, session_listen("127.0.0.1", 0, 1, &server));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_connect("127.0.0.1", server->localPort, &client));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_accept(server, &accepted));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_create_udp("127.0.0.1", 0, &udp));

    /* Buffer NULL avec taille > 0 */
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, data_send(client, NULL, 4));
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, data_recv(client, NULL, 4, NULL));
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, data_sendto(udp, NULL, 4, "127.0.0.1", 8080));
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, data_recvfrom(udp, NULL, 4, NULL, NULL, 0, NULL));
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, data_send_packet(client, NULL, 4));

    /* Appel de fonctions UDP spécifiques sur une session */
    TEST_ASSERT_EQUAL_INT(INET_ERR_MODE, data_sendto(client, buf, sizeof(buf), "127.0.0.1", 8080));
    TEST_ASSERT_EQUAL_INT(INET_ERR_MODE, data_recvfrom(client, buf, sizeof(buf), &received, NULL, 0, NULL));

    /* Appel de data_send sur une session UDP sans pair défini */
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, data_send(udp, buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, data_send_packet(udp, buf, sizeof(buf)));

    /* data_sendto */
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, data_sendto(udp, buf, sizeof(buf), NULL, 8080));
    TEST_ASSERT_EQUAL_INT(INET_ERR_INVALID_ARG, data_sendto(udp, buf, sizeof(buf), "999.999.999.999", 8080));

    /* Dépassement de capacité maximale */
    TEST_ASSERT_EQUAL_INT(INET_ERR_TOO_LARGE, data_sendto(udp, buf, DATA_UDP_MAX_PAYLOAD + 1, "127.0.0.1", 8080));
    TEST_ASSERT_EQUAL_INT(INET_ERR_TOO_LARGE, data_send_packet(client, buf, DATA_MAX_PACKET_SIZE + 1));

    session_destroy(udp);
    session_destroy(accepted);
    session_destroy(client);
    session_destroy(server);
}

/**
 * @brief Teste le transfert binaire pur en TCP avec des octets nuls 0x00 au milieu du flux
 */
void test_data_tcp_binary_transfer_with_null_bytes(void) {
    session_t *server = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;

    TEST_ASSERT_EQUAL_INT(INET_OK, session_listen("127.0.0.1", 0, 1, &server));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_connect("127.0.0.1", server->localPort, &client));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_accept(server, &accepted));

    const uint8_t txData[] = {0x01, 0x00, 0xFF, 0x00, 0x42, 0x00, 0x7F, 0x80};
    uint8_t rxData[sizeof(txData)];
    memset(rxData, 0xAA, sizeof(rxData));
    size_t received = 0;

    /* Envoi et réception de taille 0 (no-op TCP) */
    TEST_ASSERT_EQUAL_INT(INET_OK, data_send(client, NULL, 0));
    TEST_ASSERT_EQUAL_INT(INET_OK, data_recv(accepted, NULL, 0, &received));
    TEST_ASSERT_EQUAL_UINT(0, received);

    /* Envoi et réception du buffer binaire contenant des 0x00 */
    TEST_ASSERT_EQUAL_INT(INET_OK, data_send(client, txData, sizeof(txData)));
    TEST_ASSERT_EQUAL_INT(INET_OK, data_recv(accepted, rxData, sizeof(rxData), &received));
    TEST_ASSERT_EQUAL_UINT(sizeof(txData), received);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(txData, rxData, sizeof(txData));

    session_destroy(accepted);
    session_destroy(client);
    session_destroy(server);
}

/**
 * @brief Vérifie que data_recv détecte proprement la fermeture du pair distant (INET_ERR_CLOSED)
 */
void test_data_tcp_closed_detection(void) {
    session_t *server = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;

    TEST_ASSERT_EQUAL_INT(INET_OK, session_listen("127.0.0.1", 0, 1, &server));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_connect("127.0.0.1", server->localPort, &client));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_accept(server, &accepted));

    /* Le client envoie seulement 2 octets puis ferme la connexion */
    const uint8_t partial[] = {0xDE, 0xAD};
    TEST_ASSERT_EQUAL_INT(INET_OK, data_send(client, partial, sizeof(partial)));
    session_destroy(client);
    client = NULL;

    /* Le serveur tente de lire 4 octets : il doit recevoir 2 octets et le code INET_ERR_CLOSED */
    uint8_t rxBuf[4] = {0};
    size_t received = 0;
    TEST_ASSERT_EQUAL_INT(INET_ERR_CLOSED, data_recv(accepted, rxBuf, sizeof(rxBuf), &received));
    TEST_ASSERT_EQUAL_UINT(2, received);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(partial, rxBuf, 2);

    /* Un second appel sur la connexion fermée retourne immédiatement INET_ERR_CLOSED avec 0 octet */
    TEST_ASSERT_EQUAL_INT(INET_ERR_CLOSED, data_recv(accepted, rxBuf, sizeof(rxBuf), &received));
    TEST_ASSERT_EQUAL_UINT(0, received);

    session_destroy(accepted);
    session_destroy(server);
}

/**
 * @brief Teste le transfert binaire UDP, la mise à jour du pair et la réponse via data_send/data_recv
 */
void test_data_udp_binary_transfer_and_peer_reply(void) {
    session_t *nodeA = NULL;
    session_t *nodeB = NULL;

    TEST_ASSERT_EQUAL_INT(INET_OK, session_create_udp("127.0.0.1", 0, &nodeA));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_create_udp("127.0.0.1", 0, &nodeB));

    const uint8_t msgAtoB[] = {0x00, 0x11, 0x00, 0x22, 0xFF, 0x00, 0x42};
    uint8_t rxB[32];
    memset(rxB, 0xCC, sizeof(rxB));
    size_t receivedB = 0;
    char srcIp[INET_ADDRSTRLEN] = {0};
    uint16_t srcPort = 0;

    /* Envoi de A vers B via data_sendto */
    TEST_ASSERT_EQUAL_INT(INET_OK, data_sendto(nodeA, msgAtoB, sizeof(msgAtoB), "127.0.0.1", nodeB->localPort));
    TEST_ASSERT_TRUE(nodeA->hasPeer);
    TEST_ASSERT_EQUAL_STRING("127.0.0.1", nodeA->peerIp);
    TEST_ASSERT_EQUAL_UINT16(nodeB->localPort, nodeA->peerPort);

    /* Réception sur B via data_recvfrom : vérifie l'extraction de l'adresse de A */
    TEST_ASSERT_EQUAL_INT(INET_OK, data_recvfrom(nodeB, rxB, sizeof(rxB), &receivedB, srcIp, sizeof(srcIp), &srcPort));
    TEST_ASSERT_EQUAL_UINT(sizeof(msgAtoB), receivedB);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(msgAtoB, rxB, sizeof(msgAtoB));
    TEST_ASSERT_EQUAL_STRING("127.0.0.1", srcIp);
    TEST_ASSERT_EQUAL_UINT16(nodeA->localPort, srcPort);
    TEST_ASSERT_TRUE(nodeB->hasPeer);
    TEST_ASSERT_EQUAL_STRING("127.0.0.1", nodeB->peerIp);
    TEST_ASSERT_EQUAL_UINT16(nodeA->localPort, nodeB->peerPort);

    /* Réponse directe de B vers A via data_send*/
    const uint8_t replyBtoA[] = {0x99, 0x00, 0x88, 0x00, 0x77};
    uint8_t rxA[32];
    memset(rxA, 0xCC, sizeof(rxA));
    size_t receivedA = 0;

    TEST_ASSERT_EQUAL_INT(INET_OK, data_send(nodeB, replyBtoA, sizeof(replyBtoA)));
    TEST_ASSERT_EQUAL_INT(INET_OK, data_recv(nodeA, rxA, sizeof(rxA), &receivedA));
    TEST_ASSERT_EQUAL_UINT(sizeof(replyBtoA), receivedA);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(replyBtoA, rxA, sizeof(replyBtoA));

    session_destroy(nodeB);
    session_destroy(nodeA);
}

/**
 * @brief Vérifie la détection de troncature d'un datagramme UDP via MSG_TRUNC (INET_ERR_TOO_LARGE)
 */
void test_data_udp_truncation_detection(void) {
    session_t *sender = NULL;
    session_t *receiver = NULL;

    TEST_ASSERT_EQUAL_INT(INET_OK, session_create_udp("127.0.0.1", 0, &sender));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_create_udp("127.0.0.1", 0, &receiver));

    uint8_t largeDatagram[32];
    for (size_t i = 0; i < sizeof(largeDatagram); i++) {
        largeDatagram[i] = (uint8_t)(i + 1);
    }

    uint8_t smallBuf[8] = {0};
    size_t received = 0;

    TEST_ASSERT_EQUAL_INT(INET_OK, data_sendto(sender, largeDatagram, sizeof(largeDatagram), "127.0.0.1", receiver->localPort));
    TEST_ASSERT_EQUAL_INT(INET_ERR_TOO_LARGE, data_recvfrom(receiver, smallBuf, sizeof(smallBuf), &received, NULL, 0, NULL));
    TEST_ASSERT_EQUAL_UINT(sizeof(smallBuf), received);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(largeDatagram, smallBuf, sizeof(smallBuf));

    session_destroy(receiver);
    session_destroy(sender);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_data_null_and_mode_errors);
    RUN_TEST(test_data_tcp_binary_transfer_with_null_bytes);
    RUN_TEST(test_data_tcp_closed_detection);
    RUN_TEST(test_data_udp_binary_transfer_and_peer_reply);
    RUN_TEST(test_data_udp_truncation_detection);

    return UNITY_END();
}
