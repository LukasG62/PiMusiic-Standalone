/**
 * @file cmd_ping.test.c
 * @brief Tests unitaires pour le handler de la commande MPP PING
 */

#include "unity.h"
#include "pi2iserv/commands/cmd_ping.h"

#include <stdint.h>

void setUp(void) {
}

void tearDown(void) {
}

/**
 * @brief Vérifie le traitement nominal d'une requête PING vide
 */
void test_cmd_ping_nominal(void) {
    mpp_request_t req = {MPP_OP_PING, false, {0}, NULL, 0};
    mpp_response_t resp = {MPP_STATUS_INTERNAL_ERROR, (uint8_t *)0x1, 99};

    TEST_ASSERT_EQUAL_INT(MPP_STATUS_OK, cmd_ping_handle(&req, &resp, -1, NULL));
    TEST_ASSERT_NULL(resp.body);
    TEST_ASSERT_EQUAL_UINT32(0, resp.bodyLen);
}

/**
 * @brief Vérifie le rejet d'une requête PING contenant un corps
 */
void test_cmd_ping_nonzero_body(void) {
    uint8_t byte = 0x42;
    mpp_request_t req = {MPP_OP_PING, false, {0}, &byte, 1};
    mpp_response_t resp = {0};

    TEST_ASSERT_EQUAL_INT(MPP_STATUS_BAD_FRAME, cmd_ping_handle(&req, &resp, -1, NULL));
}

/**
 * @brief Vérifie les gardes NULL de cmd_ping_handle
 */
void test_cmd_ping_null_safety(void) {
    mpp_request_t req = {MPP_OP_PING, false, {0}, NULL, 0};
    mpp_response_t resp = {0};

    TEST_ASSERT_EQUAL_INT(MPP_STATUS_INTERNAL_ERROR, cmd_ping_handle(NULL, &resp, -1, NULL));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_INTERNAL_ERROR, cmd_ping_handle(&req, NULL, -1, NULL));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_INTERNAL_ERROR, cmd_ping_handle(NULL, NULL, -1, NULL));
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_cmd_ping_nominal);
    RUN_TEST(test_cmd_ping_nonzero_body);
    RUN_TEST(test_cmd_ping_null_safety);

    return UNITY_END();
}
