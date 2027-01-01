/**
 * @file mpp.test.c
 * @brief Tests unitaires pour le codec binaire MPP 2.0
 */

#include "unity.h"
#include "shared/inet/mpp.h"

#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

static void open_tcp_pair(session_t **listener, session_t **client, session_t **accepted) {
    TEST_ASSERT_EQUAL_INT(INET_OK, session_listen("127.0.0.1", 0, 2, listener));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_connect("127.0.0.1", (*listener)->localPort, client));
    TEST_ASSERT_EQUAL_INT(INET_OK, session_accept(*listener, accepted));
}

static void close_tcp_pair(session_t *listener, session_t *client, session_t *accepted) {
    session_destroy(accepted);
    session_destroy(client);
    session_destroy(listener);
}

void setUp(void) {
}

void tearDown(void) {
}

/**
 * @brief Vérifie les fonctions de conversion en chaînes de caractères
 */
void test_mpp_strings(void) {
    const mpp_err_t errs[] = {
        MPP_OK,
        MPP_ERR_INVALID_ARG,
        MPP_ERR_ALLOC,
        MPP_ERR_IO,
        MPP_ERR_CLOSED,
        MPP_ERR_BAD_VERSION,
        MPP_ERR_BAD_FRAME,
        MPP_ERR_PAYLOAD_TOO_LARGE,
        MPP_ERR_BUFFER_TOO_SMALL,
        (mpp_err_t)-999
    };
    for (size_t i = 0; i < sizeof(errs) / sizeof(errs[0]); i++) {
        const char *s = mpp_strerror(errs[i]);
        TEST_ASSERT_NOT_NULL(s);
        TEST_ASSERT_GREATER_THAN_UINT(0, strlen(s));
    }

    const mpp_opcode_t opCodes[] = {
        MPP_OP_INVALID,
        MPP_OP_PING,
        MPP_OP_REGISTER,
        MPP_OP_LOGIN,
        MPP_OP_LOGOUT,
        MPP_OP_LIST_MUSIC,
        MPP_OP_GET_MUSIC,
        MPP_OP_CREATE_MUSIC,
        MPP_OP_UPDATE_MUSIC,
        MPP_OP_DELETE_MUSIC,
        MPP_OP_LIST_INSTRUMENT,
        MPP_OP_GET_INSTRUMENT,
        MPP_OP_CREATE_INSTRUMENT,
        MPP_OP_UPDATE_INSTRUMENT,
        MPP_OP_DELETE_INSTRUMENT,
        MPP_OP_LIST_SAMPLE,
        MPP_OP_GET_SAMPLE,
        MPP_OP_UPLOAD_SAMPLE,
        MPP_OP_DELETE_SAMPLE,
        (mpp_opcode_t)0xFF
    };
    for (size_t i = 0; i < sizeof(opCodes) / sizeof(opCodes[0]); i++) {
        const char *s = mpp_opcode_to_str(opCodes[i]);
        TEST_ASSERT_NOT_NULL(s);
        TEST_ASSERT_GREATER_THAN_UINT(0, strlen(s));
    }

    const mpp_status_t statuses[] = {
        MPP_STATUS_OK,
        MPP_STATUS_CREATED,
        MPP_STATUS_BAD_VERSION,
        MPP_STATUS_BAD_FRAME,
        MPP_STATUS_UNKNOWN_OPCODE,
        MPP_STATUS_PAYLOAD_TOO_LARGE,
        MPP_STATUS_UNAUTHORIZED,
        MPP_STATUS_TOKEN_EXPIRED,
        MPP_STATUS_INVALID_CREDENTIALS,
        MPP_STATUS_CONFLICT_USER,
        MPP_STATUS_NOT_FOUND,
        MPP_STATUS_CONFLICT,
        MPP_STATUS_INTERNAL_ERROR,
        (mpp_status_t)0xEE
    };
    for (size_t i = 0; i < sizeof(statuses) / sizeof(statuses[0]); i++) {
        const char *s = mpp_status_to_str(statuses[i]);
        TEST_ASSERT_NOT_NULL(s);
        TEST_ASSERT_GREATER_THAN_UINT(0, strlen(s));
    }
}

/**
 * @brief Vérifie les gardes NULL et les arguments invalides du codec
 */
void test_mpp_null_safety_and_invalid_args(void) {
    mpp_request_destroy(NULL);
    mpp_response_destroy(NULL);

    session_t *listener = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;
    open_tcp_pair(&listener, &client, &accepted);

    mpp_request_t req;
    mpp_response_t resp;
    memset(&req, 0xAA, sizeof(req));
    memset(&resp, 0xAA, sizeof(resp));

    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_send_request(NULL, &req));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_send_request(client, NULL));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_recv_request(NULL, &req));
    TEST_ASSERT_EQUAL_INT(MPP_OP_INVALID, req.opCode);
    TEST_ASSERT_FALSE(req.hasToken);
    TEST_ASSERT_NULL(req.body);
    TEST_ASSERT_EQUAL_UINT32(0, req.bodyLen);
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_recv_request(accepted, NULL));

    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_send_response(NULL, &resp));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_send_response(accepted, NULL));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_recv_response(NULL, &resp));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_OK, resp.status);
    TEST_ASSERT_NULL(resp.body);
    TEST_ASSERT_EQUAL_UINT32(0, resp.bodyLen);
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_recv_response(client, NULL));

    mpp_request_t nullBodyReq = {MPP_OP_PING, false, {0}, NULL, 4};
    mpp_response_t nullBodyResp = {MPP_STATUS_OK, NULL, 4};
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_send_request(client, &nullBodyReq));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_send_response(accepted, &nullBodyResp));

    uint8_t dummy = 0;
    mpp_request_t tooLargeReq = {MPP_OP_PING, false, {0}, &dummy, MPP_MAX_BODY_SIZE + 1U};
    mpp_response_t tooLargeResp = {MPP_STATUS_OK, &dummy, MPP_MAX_BODY_SIZE + 1U};
    TEST_ASSERT_EQUAL_INT(MPP_ERR_PAYLOAD_TOO_LARGE, mpp_send_request(client, &tooLargeReq));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_PAYLOAD_TOO_LARGE, mpp_send_response(accepted, &tooLargeResp));

    close_tcp_pair(listener, client, accepted);

    mpp_reader_init(NULL, &dummy, 1);
    mpp_writer_init(NULL, &dummy, 1);
    TEST_ASSERT_EQUAL_UINT(0, mpp_reader_remaining(NULL));

    uint8_t u8 = 0;
    uint16_t u16 = 0;
    uint32_t u32 = 0;
    char str[8];
    mpp_reader_t badReader;
    mpp_writer_t badWriter;
    mpp_reader_init(&badReader, NULL, 4);
    mpp_writer_init(&badWriter, NULL, 4);

    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_read_u8(NULL, &u8));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_read_u8(&badReader, &u8));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_read_u16(NULL, &u16));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_read_u16(&badReader, &u16));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_read_u32(NULL, &u32));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_read_u32(&badReader, &u32));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_read_bytes(NULL, &u8, 1));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_read_bytes(&badReader, &u8, 1));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_read_str8(NULL, str, sizeof(str), NULL));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_read_str8(&badReader, str, sizeof(str), NULL));

    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_write_u8(NULL, 1));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_write_u8(&badWriter, 1));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_write_u16(NULL, 1));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_write_u16(&badWriter, 1));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_write_u32(NULL, 1));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_write_u32(&badWriter, 1));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_write_bytes(NULL, &dummy, 1));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_write_bytes(&badWriter, &dummy, 1));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_write_str8(NULL, "a", 1));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_write_str8(&badWriter, "a", 1));

    mpp_reader_t validReader;
    mpp_reader_init(&validReader, &dummy, 1);
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_read_u8(&validReader, NULL));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_read_u16(&validReader, NULL));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_read_u32(&validReader, NULL));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_read_str8(&validReader, NULL, 8, NULL));
}

/**
 * @brief Vérifie le rejet d'une session UDP par les fonctions d'E/S MPP
 */
void test_mpp_rejects_udp_sessions(void) {
    session_t *udp = NULL;
    TEST_ASSERT_EQUAL_INT(INET_OK, session_create_udp("127.0.0.1", 0, &udp));

    mpp_request_t req = {MPP_OP_PING, false, {0}, NULL, 0};
    mpp_response_t resp = {MPP_STATUS_OK, NULL, 0};
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_send_request(udp, &req));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_recv_request(udp, &req));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_send_response(udp, &resp));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_recv_response(udp, &resp));

    session_destroy(udp);
}

/**
 * @brief Vérifie l'idempotence des destructeurs et l'effacement du jeton
 */
void test_mpp_destroy_idempotent_and_wipes_token(void) {
    mpp_request_t req = {0};
    req.opCode = MPP_OP_LOGOUT;
    req.hasToken = true;
    memset(req.token, 0xA5, sizeof(req.token));
    req.body = malloc(4);
    TEST_ASSERT_NOT_NULL(req.body);
    req.bodyLen = 4;

    mpp_request_destroy(&req);
    TEST_ASSERT_NULL(req.body);
    TEST_ASSERT_EQUAL_UINT32(0, req.bodyLen);
    TEST_ASSERT_FALSE(req.hasToken);
    uint8_t zeroToken[MPP_TOKEN_SIZE] = {0};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(zeroToken, req.token, MPP_TOKEN_SIZE);

    mpp_request_destroy(&req);
    TEST_ASSERT_NULL(req.body);
    TEST_ASSERT_FALSE(req.hasToken);

    mpp_response_t resp = {MPP_STATUS_OK, malloc(8), 8};
    TEST_ASSERT_NOT_NULL(resp.body);
    mpp_response_destroy(&resp);
    TEST_ASSERT_NULL(resp.body);
    TEST_ASSERT_EQUAL_UINT32(0, resp.bodyLen);
    mpp_response_destroy(&resp);
    TEST_ASSERT_NULL(resp.body);
}

/**
 * @brief Vérifie l'encodage exact d'une requête PING vide sur TCP
 */
void test_mpp_tcp_roundtrip_ping_exact_wire(void) {
    session_t *listener = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;
    open_tcp_pair(&listener, &client, &accepted);

    mpp_request_t tx = {MPP_OP_PING, false, {0}, NULL, 0};
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_request(client, &tx));

    const uint8_t expected[MPP_HEADER_SIZE] = {0x50, 0x49, 0x20, 0x01, 0x00, 0x00, 0x00, 0x00};
    uint8_t wire[MPP_HEADER_SIZE] = {0};
    TEST_ASSERT_EQUAL_INT(INET_OK, data_recv(accepted, wire, sizeof(wire), NULL));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, wire, sizeof(expected));

    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_request(client, &tx));
    mpp_request_t rx = {0};
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_recv_request(accepted, &rx));
    TEST_ASSERT_EQUAL_INT(MPP_OP_PING, rx.opCode);
    TEST_ASSERT_FALSE(rx.hasToken);
    TEST_ASSERT_NULL(rx.body);
    TEST_ASSERT_EQUAL_UINT32(0, rx.bodyLen);

    mpp_request_destroy(&rx);
    close_tcp_pair(listener, client, accepted);
}

/**
 * @brief Vérifie une requête authentifiée avec octets nuls sur le fil et en décodage
 */
void test_mpp_tcp_roundtrip_auth_request_and_wire_bytes(void) {
    session_t *listener = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;
    open_tcp_pair(&listener, &client, &accepted);

    uint8_t body[] = {0x00, 0xDE, 0x00, 0xAD, 0xBE, 0xEF, 0x00};
    mpp_request_t tx = {0};
    tx.opCode = MPP_OP_CREATE_MUSIC;
    tx.hasToken = true;
    for (size_t i = 0; i < MPP_TOKEN_SIZE; i++) tx.token[i] = (uint8_t)(0x10U + i);
    tx.body = body;
    tx.bodyLen = sizeof(body);

    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_request(client, &tx));

    uint8_t expected[MPP_HEADER_SIZE + MPP_TOKEN_SIZE + sizeof(body)] = {
        0x50, 0x49, 0x22, 0x22, 0x00, 0x00, 0x00, 0x07
    };
    memcpy(expected + MPP_HEADER_SIZE, tx.token, MPP_TOKEN_SIZE);
    memcpy(expected + MPP_HEADER_SIZE + MPP_TOKEN_SIZE, body, sizeof(body));

    uint8_t wire[sizeof(expected)] = {0};
    TEST_ASSERT_EQUAL_INT(INET_OK, data_recv(accepted, wire, sizeof(wire), NULL));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, wire, sizeof(expected));

    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_request(client, &tx));
    mpp_request_t rx = {0};
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_recv_request(accepted, &rx));
    TEST_ASSERT_EQUAL_INT(MPP_OP_CREATE_MUSIC, rx.opCode);
    TEST_ASSERT_TRUE(rx.hasToken);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(tx.token, rx.token, MPP_TOKEN_SIZE);
    TEST_ASSERT_EQUAL_UINT32(sizeof(body), rx.bodyLen);
    TEST_ASSERT_NOT_NULL(rx.body);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(body, rx.body, sizeof(body));

    mpp_request_destroy(&rx);
    close_tcp_pair(listener, client, accepted);
}

/**
 * @brief Vérifie l'aller-retour d'une trame dépassant 512 octets
 */
void test_mpp_tcp_roundtrip_large_frame_heap_path(void) {
    session_t *listener = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;
    open_tcp_pair(&listener, &client, &accepted);

    uint8_t payload[2048];
    for (size_t i = 0; i < sizeof(payload); i++) payload[i] = (uint8_t)(i & 0xFFU);

    mpp_request_t txReq = {0};
    txReq.opCode = MPP_OP_UPLOAD_SAMPLE;
    txReq.hasToken = true;
    memset(txReq.token, 0x5A, MPP_TOKEN_SIZE);
    txReq.body = payload;
    txReq.bodyLen = sizeof(payload);

    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_request(client, &txReq));
    mpp_request_t rxReq = {0};
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_recv_request(accepted, &rxReq));
    TEST_ASSERT_EQUAL_INT(MPP_OP_UPLOAD_SAMPLE, rxReq.opCode);
    TEST_ASSERT_TRUE(rxReq.hasToken);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(txReq.token, rxReq.token, MPP_TOKEN_SIZE);
    TEST_ASSERT_EQUAL_UINT32(sizeof(payload), rxReq.bodyLen);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, rxReq.body, sizeof(payload));

    mpp_response_t txResp = {MPP_STATUS_OK, payload, sizeof(payload)};
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_response(accepted, &txResp));
    mpp_response_t rxResp = {0};
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_recv_response(client, &rxResp));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_OK, rxResp.status);
    TEST_ASSERT_EQUAL_UINT32(sizeof(payload), rxResp.bodyLen);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, rxResp.body, sizeof(payload));

    mpp_request_destroy(&rxReq);
    mpp_response_destroy(&rxResp);
    close_tcp_pair(listener, client, accepted);
}

/**
 * @brief Vérifie l'encodage exact d'une réponse vide et l'échange d'une réponse binaire
 */
void test_mpp_tcp_roundtrip_response_empty_and_binary(void) {
    session_t *listener = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;
    open_tcp_pair(&listener, &client, &accepted);

    mpp_response_t emptyResp = {MPP_STATUS_OK, NULL, 0};
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_response(accepted, &emptyResp));

    const uint8_t expected[MPP_HEADER_SIZE] = {0x50, 0x49, 0x21, 0x00, 0x00, 0x00, 0x00, 0x00};
    uint8_t wire[MPP_HEADER_SIZE] = {0};
    TEST_ASSERT_EQUAL_INT(INET_OK, data_recv(client, wire, sizeof(wire), NULL));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, wire, sizeof(expected));

    uint8_t body[] = {0x00, 0x01, 0x02, 0x00, 0xFF};
    mpp_response_t tx = {MPP_STATUS_CREATED, body, sizeof(body)};
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_send_response(accepted, &tx));

    mpp_response_t rx = {0};
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_recv_response(client, &rx));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_CREATED, rx.status);
    TEST_ASSERT_EQUAL_UINT32(sizeof(body), rx.bodyLen);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(body, rx.body, sizeof(body));

    mpp_response_destroy(&rx);
    close_tcp_pair(listener, client, accepted);
}

static mpp_err_t inject_raw_and_recv_req(const uint8_t *raw, size_t rawLen) {
    session_t *listener = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;
    open_tcp_pair(&listener, &client, &accepted);

    if (raw && rawLen > 0) TEST_ASSERT_EQUAL_INT(INET_OK, data_send(client, raw, rawLen));
    TEST_ASSERT_EQUAL_INT(0, shutdown(client->fd, SHUT_WR));

    mpp_request_t req = {0};
    mpp_err_t err = mpp_recv_request(accepted, &req);
    mpp_request_destroy(&req);
    close_tcp_pair(listener, client, accepted);
    return err;
}

static mpp_err_t inject_raw_and_recv_resp(const uint8_t *raw, size_t rawLen) {
    session_t *listener = NULL;
    session_t *client = NULL;
    session_t *accepted = NULL;
    open_tcp_pair(&listener, &client, &accepted);

    if (raw && rawLen > 0) TEST_ASSERT_EQUAL_INT(INET_OK, data_send(accepted, raw, rawLen));
    TEST_ASSERT_EQUAL_INT(0, shutdown(accepted->fd, SHUT_WR));

    mpp_response_t resp = {0};
    mpp_err_t err = mpp_recv_response(client, &resp);
    mpp_response_destroy(&resp);
    close_tcp_pair(listener, client, accepted);
    return err;
}

/**
 * @brief Vérifie le rejet de tous les cas d'en-tête ou de trame invalides
 */
void test_mpp_recv_protocol_rejections(void) {
    TEST_ASSERT_EQUAL_INT(MPP_ERR_CLOSED, inject_raw_and_recv_req(NULL, 0));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_CLOSED, inject_raw_and_recv_resp(NULL, 0));

    const uint8_t truncHdr[4] = {0x50, 0x49, 0x20, 0x01};
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_FRAME, inject_raw_and_recv_req(truncHdr, sizeof(truncHdr)));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_FRAME, inject_raw_and_recv_resp(truncHdr, sizeof(truncHdr)));

    const uint8_t badMagicReq[MPP_HEADER_SIZE] = {0x50, 0x4A, 0x20, 0x01, 0x00, 0x00, 0x00, 0x00};
    const uint8_t badMagicResp[MPP_HEADER_SIZE] = {0x50, 0x4A, 0x21, 0x00, 0x00, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_FRAME, inject_raw_and_recv_req(badMagicReq, sizeof(badMagicReq)));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_FRAME, inject_raw_and_recv_resp(badMagicResp, sizeof(badMagicResp)));

    const uint8_t badVer1Req[MPP_HEADER_SIZE] = {0x50, 0x49, 0x10, 0x01, 0x00, 0x00, 0x00, 0x00};
    const uint8_t badVer3Req[MPP_HEADER_SIZE] = {0x50, 0x49, 0x30, 0x01, 0x00, 0x00, 0x00, 0x00};
    const uint8_t badVer1Resp[MPP_HEADER_SIZE] = {0x50, 0x49, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00};
    const uint8_t badVer3Resp[MPP_HEADER_SIZE] = {0x50, 0x49, 0x31, 0x00, 0x00, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_VERSION, inject_raw_and_recv_req(badVer1Req, sizeof(badVer1Req)));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_VERSION, inject_raw_and_recv_req(badVer3Req, sizeof(badVer3Req)));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_VERSION, inject_raw_and_recv_resp(badVer1Resp, sizeof(badVer1Resp)));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_VERSION, inject_raw_and_recv_resp(badVer3Resp, sizeof(badVer3Resp)));

    const uint8_t resFlag1[MPP_HEADER_SIZE] = {0x50, 0x49, 0x24, 0x01, 0x00, 0x00, 0x00, 0x00};
    const uint8_t resFlag2[MPP_HEADER_SIZE] = {0x50, 0x49, 0x28, 0x01, 0x00, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_FRAME, inject_raw_and_recv_req(resFlag1, sizeof(resFlag1)));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_FRAME, inject_raw_and_recv_req(resFlag2, sizeof(resFlag2)));

    const uint8_t respWithToken[MPP_HEADER_SIZE] = {0x50, 0x49, 0x23, 0x00, 0x00, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_FRAME, inject_raw_and_recv_req(respWithToken, sizeof(respWithToken)));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_FRAME, inject_raw_and_recv_resp(respWithToken, sizeof(respWithToken)));

    const uint8_t validRespHdr[MPP_HEADER_SIZE] = {0x50, 0x49, 0x21, 0x00, 0x00, 0x00, 0x00, 0x00};
    const uint8_t validReqHdr[MPP_HEADER_SIZE] = {0x50, 0x49, 0x20, 0x01, 0x00, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_FRAME, inject_raw_and_recv_req(validRespHdr, sizeof(validRespHdr)));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_FRAME, inject_raw_and_recv_resp(validReqHdr, sizeof(validReqHdr)));

    uint32_t overLen = MPP_MAX_BODY_SIZE + 1U;
    const uint8_t tooLargeReq[MPP_HEADER_SIZE] = {
        0x50, 0x49, 0x20, 0x01,
        (uint8_t)((overLen >> 24) & 0xFFU),
        (uint8_t)((overLen >> 16) & 0xFFU),
        (uint8_t)((overLen >> 8) & 0xFFU),
        (uint8_t)(overLen & 0xFFU)
    };
    const uint8_t tooLargeResp[MPP_HEADER_SIZE] = {
        0x50, 0x49, 0x21, 0x00,
        (uint8_t)((overLen >> 24) & 0xFFU),
        (uint8_t)((overLen >> 16) & 0xFFU),
        (uint8_t)((overLen >> 8) & 0xFFU),
        (uint8_t)(overLen & 0xFFU)
    };
    TEST_ASSERT_EQUAL_INT(MPP_ERR_PAYLOAD_TOO_LARGE, inject_raw_and_recv_req(tooLargeReq, sizeof(tooLargeReq)));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_PAYLOAD_TOO_LARGE, inject_raw_and_recv_resp(tooLargeResp, sizeof(tooLargeResp)));

    uint8_t truncToken[MPP_HEADER_SIZE + 10] = {0x50, 0x49, 0x22, 0x12, 0x00, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_FRAME, inject_raw_and_recv_req(truncToken, sizeof(truncToken)));

    uint8_t truncBodyReq[MPP_HEADER_SIZE + 5] = {0x50, 0x49, 0x20, 0x01, 0x00, 0x00, 0x00, 0x0A};
    uint8_t truncBodyResp[MPP_HEADER_SIZE + 5] = {0x50, 0x49, 0x21, 0x00, 0x00, 0x00, 0x00, 0x0A};
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_FRAME, inject_raw_and_recv_req(truncBodyReq, sizeof(truncBodyReq)));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_FRAME, inject_raw_and_recv_resp(truncBodyResp, sizeof(truncBodyResp)));
}

/**
 * @brief Vérifie l'aller-retour des primitives des curseurs Big Endian
 */
void test_mpp_cursor_primitives_roundtrip(void) {
    uint8_t buf[512];
    mpp_writer_t writer;
    mpp_writer_init(&writer, buf, sizeof(buf));

    const uint8_t rawBytes[4] = {0x00, 0x11, 0x22, 0xFF};
    char maxStr[256];
    memset(maxStr, 'x', 255);
    maxStr[255] = '\0';

    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_write_u8(&writer, 0xAB));
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_write_u16(&writer, 0x1234));
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_write_u32(&writer, 0x12345678U));
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_write_bytes(&writer, rawBytes, sizeof(rawBytes)));
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_write_str8(&writer, "", 0));
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_write_str8(&writer, maxStr, 255));

    const uint8_t expectedPrefix[] = {
        0xAB,
        0x12, 0x34,
        0x12, 0x34, 0x56, 0x78,
        0x00, 0x11, 0x22, 0xFF,
        0x00
    };
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expectedPrefix, buf, sizeof(expectedPrefix));

    mpp_reader_t reader;
    mpp_reader_init(&reader, buf, writer.offset);

    uint8_t outU8 = 0;
    uint16_t outU16 = 0;
    uint32_t outU32 = 0;
    uint8_t outBytes[4] = {0};
    char outEmpty[4] = {0x7F, 0x7F, 0x7F, 0x7F};
    char outMax[256] = {0};
    size_t outLen = 999;

    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_read_u8(&reader, &outU8));
    TEST_ASSERT_EQUAL_HEX8(0xAB, outU8);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_read_u16(&reader, &outU16));
    TEST_ASSERT_EQUAL_HEX16(0x1234, outU16);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_read_u32(&reader, &outU32));
    TEST_ASSERT_EQUAL_HEX32(0x12345678U, outU32);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_read_bytes(&reader, outBytes, sizeof(outBytes)));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(rawBytes, outBytes, sizeof(rawBytes));
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_read_str8(&reader, outEmpty, sizeof(outEmpty), &outLen));
    TEST_ASSERT_EQUAL_UINT(0, outLen);
    TEST_ASSERT_EQUAL_STRING("", outEmpty);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_read_str8(&reader, outMax, sizeof(outMax), NULL));
    TEST_ASSERT_EQUAL_STRING(maxStr, outMax);
    TEST_ASSERT_EQUAL_UINT(0, mpp_reader_remaining(&reader));
}

/**
 * @brief Vérifie les dépassements et troncatures sans modification d'offset
 */
void test_mpp_cursor_truncation_and_overflow_keep_offset(void) {
    uint8_t small[3] = {0x02, 'a', 'b'};
    mpp_reader_t reader;
    mpp_reader_init(&reader, small, sizeof(small));

    uint16_t u16 = 0;
    uint32_t u32 = 0;
    uint8_t bytes[4] = {0};
    char str[4] = {0};

    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_FRAME, mpp_read_u32(&reader, &u32));
    TEST_ASSERT_EQUAL_UINT(0, reader.offset);
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_FRAME, mpp_read_bytes(&reader, bytes, sizeof(bytes)));
    TEST_ASSERT_EQUAL_UINT(0, reader.offset);
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BUFFER_TOO_SMALL, mpp_read_str8(&reader, str, 2, NULL));
    TEST_ASSERT_EQUAL_UINT(0, reader.offset);

    uint8_t truncStr[2] = {0x05, 'a'};
    mpp_reader_init(&reader, truncStr, sizeof(truncStr));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_FRAME, mpp_read_str8(&reader, str, sizeof(str), NULL));
    TEST_ASSERT_EQUAL_UINT(0, reader.offset);

    uint8_t oneByte[1] = {0x01};
    mpp_reader_init(&reader, oneByte, sizeof(oneByte));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_FRAME, mpp_read_u16(&reader, &u16));
    TEST_ASSERT_EQUAL_UINT(0, reader.offset);

    uint8_t empty[1] = {0};
    mpp_reader_init(&reader, empty, 0);
    uint8_t u8 = 0;
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_FRAME, mpp_read_u8(&reader, &u8));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_FRAME, mpp_read_str8(&reader, str, sizeof(str), NULL));

    uint8_t out[3] = {0};
    mpp_writer_t writer;
    mpp_writer_init(&writer, out, sizeof(out));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BUFFER_TOO_SMALL, mpp_write_u32(&writer, 1));
    TEST_ASSERT_EQUAL_UINT(0, writer.offset);
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BUFFER_TOO_SMALL, mpp_write_bytes(&writer, bytes, 4));
    TEST_ASSERT_EQUAL_UINT(0, writer.offset);
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BUFFER_TOO_SMALL, mpp_write_str8(&writer, "abc", 3));
    TEST_ASSERT_EQUAL_UINT(0, writer.offset);

    char tooLong[256];
    memset(tooLong, 'z', sizeof(tooLong));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_write_str8(&writer, tooLong, sizeof(tooLong)));
    TEST_ASSERT_EQUAL_UINT(0, writer.offset);
}

/**
 * @brief Vérifie le comportement des curseurs sur longueur nulle et octet nul embarqué
 */
void test_mpp_cursor_zero_len_and_embedded_nul(void) {
    uint8_t buf[16] = {0};
    mpp_reader_t reader;
    mpp_writer_t writer;

    mpp_reader_init(&reader, NULL, 0);
    mpp_writer_init(&writer, NULL, 0);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_read_bytes(&reader, NULL, 0));
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_write_bytes(&writer, NULL, 0));

    mpp_reader_init(&reader, buf, sizeof(buf));
    mpp_writer_init(&writer, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_read_bytes(&reader, NULL, 0));
    TEST_ASSERT_EQUAL_UINT(0, reader.offset);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_write_bytes(&writer, NULL, 0));
    TEST_ASSERT_EQUAL_UINT(0, writer.offset);
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_read_bytes(&reader, NULL, 1));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_write_bytes(&writer, NULL, 1));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_write_str8(&writer, NULL, 1));
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_write_str8(&writer, NULL, 0));
    TEST_ASSERT_EQUAL_UINT(1, writer.offset);

    const char badStr[5] = {'a', 'b', '\0', 'c', 'd'};
    TEST_ASSERT_EQUAL_INT(MPP_ERR_INVALID_ARG, mpp_write_str8(&writer, badStr, sizeof(badStr)));
    TEST_ASSERT_EQUAL_UINT(1, writer.offset);

    const uint8_t badWire[6] = {0x05, 'a', 'b', '\0', 'c', 'd'};
    char outStr[16] = {0};
    mpp_reader_init(&reader, badWire, sizeof(badWire));
    TEST_ASSERT_EQUAL_INT(MPP_ERR_BAD_FRAME, mpp_read_str8(&reader, outStr, sizeof(outStr), NULL));
    TEST_ASSERT_EQUAL_UINT(0, reader.offset);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_mpp_strings);
    RUN_TEST(test_mpp_null_safety_and_invalid_args);
    RUN_TEST(test_mpp_rejects_udp_sessions);
    RUN_TEST(test_mpp_destroy_idempotent_and_wipes_token);
    RUN_TEST(test_mpp_tcp_roundtrip_ping_exact_wire);
    RUN_TEST(test_mpp_tcp_roundtrip_auth_request_and_wire_bytes);
    RUN_TEST(test_mpp_tcp_roundtrip_large_frame_heap_path);
    RUN_TEST(test_mpp_tcp_roundtrip_response_empty_and_binary);
    RUN_TEST(test_mpp_recv_protocol_rejections);
    RUN_TEST(test_mpp_cursor_primitives_roundtrip);
    RUN_TEST(test_mpp_cursor_truncation_and_overflow_keep_offset);
    RUN_TEST(test_mpp_cursor_zero_len_and_embedded_nul);

    return UNITY_END();
}
