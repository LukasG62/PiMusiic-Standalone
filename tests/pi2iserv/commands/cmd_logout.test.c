/**
 * @file cmd_logout.test.c
 * @brief Tests unitaires pour le handler MPP LOGOUT de Pi2iServ
 */

#include "unity.h"
#include "pi2iserv/commands/cmd_context.h"
#include "pi2iserv/commands/cmd_logout.h"
#include "pi2iserv/core/session_store.h"

#include <stdint.h>
#include <string.h>

static session_store_t *s_sessions = NULL;
static cmd_context_t s_ctx;

void setUp(void) {
    s_sessions = NULL;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_create(60, 5, &s_sessions));
    s_ctx.db = NULL;
    s_ctx.sessions = s_sessions;
}

void tearDown(void) {
    session_store_destroy(s_sessions);
    s_sessions = NULL;
    s_ctx.db = NULL;
    s_ctx.sessions = NULL;
}

/**
 * @brief Vérifie les gardes NULL de cmd_logout_handle
 */
void test_cmd_logout_null_guards(void) {
    mpp_request_t req = {0};
    mpp_response_t resp = {0};
    cmd_context_t emptyCtx = {NULL, NULL};

    TEST_ASSERT_EQUAL_INT(MPP_STATUS_INTERNAL_ERROR, cmd_logout_handle(NULL, &resp, 1, &s_ctx));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_INTERNAL_ERROR, cmd_logout_handle(&req, NULL, 1, &s_ctx));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_INTERNAL_ERROR, cmd_logout_handle(&req, &resp, 1, NULL));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_INTERNAL_ERROR, cmd_logout_handle(&req, &resp, 1, &emptyCtx));
}

/**
 * @brief Vérifie le rejet d'une requête LOGOUT sans token
 */
void test_cmd_logout_missing_token(void) {
    mpp_request_t req = {MPP_OP_LOGOUT, false, {0}, NULL, 0};
    mpp_response_t resp = {0};

    TEST_ASSERT_EQUAL_INT(MPP_STATUS_UNAUTHORIZED, cmd_logout_handle(&req, &resp, -1, &s_ctx));
    TEST_ASSERT_NULL(resp.body);
    TEST_ASSERT_EQUAL_UINT32(0U, resp.bodyLen);
}

/**
 * @brief Vérifie qu'un LOGOUT avec corps non vide renvoie BAD_FRAME sans révoquer le token
 */
void test_cmd_logout_bad_frame_preserves_session(void) {
    uint8_t token[MPP_TOKEN_SIZE] = {0};
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(s_sessions, 7, token, NULL));

    uint8_t extra = 0x55;
    mpp_request_t req = {MPP_OP_LOGOUT, true, {0}, &extra, 1};
    memcpy(req.token, token, MPP_TOKEN_SIZE);
    mpp_response_t resp = {0};

    TEST_ASSERT_EQUAL_INT(MPP_STATUS_BAD_FRAME, cmd_logout_handle(&req, &resp, 7, &s_ctx));
    TEST_ASSERT_EQUAL_UINT(1U, session_store_count(s_sessions));

    int64_t uid = 0;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(s_sessions, token, false, &uid));
    TEST_ASSERT_EQUAL_INT64(7, uid);
}

/**
 * @brief Vérifie la révocation nominale d'une session sans affecter les autres sessions
 */
void test_cmd_logout_nominal(void) {
    uint8_t t1[MPP_TOKEN_SIZE] = {0};
    uint8_t t2[MPP_TOKEN_SIZE] = {0};
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(s_sessions, 7, t1, NULL));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(s_sessions, 7, t2, NULL));

    mpp_request_t req = {MPP_OP_LOGOUT, true, {0}, NULL, 0};
    memcpy(req.token, t1, MPP_TOKEN_SIZE);
    mpp_response_t resp = {0};

    TEST_ASSERT_EQUAL_INT(MPP_STATUS_OK, cmd_logout_handle(&req, &resp, 7, &s_ctx));
    TEST_ASSERT_NULL(resp.body);
    TEST_ASSERT_EQUAL_UINT32(0U, resp.bodyLen);
    TEST_ASSERT_EQUAL_UINT(1U, session_store_count(s_sessions));

    int64_t uid = 0;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_NOT_FOUND, session_store_validate(s_sessions, t1, false, &uid));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(s_sessions, t2, false, &uid));
    TEST_ASSERT_EQUAL_INT64(7, uid);
}

/**
 * @brief Vérifie le statut UNAUTHORIZED sur token inconnu ou double LOGOUT
 */
void test_cmd_logout_unknown_and_double_logout(void) {
    mpp_request_t unknownReq = {MPP_OP_LOGOUT, true, {0}, NULL, 0};
    memset(unknownReq.token, 0xCC, MPP_TOKEN_SIZE);
    mpp_response_t resp = {0};

    TEST_ASSERT_EQUAL_INT(MPP_STATUS_UNAUTHORIZED, cmd_logout_handle(&unknownReq, &resp, 1, &s_ctx));

    uint8_t token[MPP_TOKEN_SIZE] = {0};
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_issue(s_sessions, 9, token, NULL));

    mpp_request_t req = {MPP_OP_LOGOUT, true, {0}, NULL, 0};
    memcpy(req.token, token, MPP_TOKEN_SIZE);

    TEST_ASSERT_EQUAL_INT(MPP_STATUS_OK, cmd_logout_handle(&req, &resp, 9, &s_ctx));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_UNAUTHORIZED, cmd_logout_handle(&req, &resp, 9, &s_ctx));
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_cmd_logout_null_guards);
    RUN_TEST(test_cmd_logout_missing_token);
    RUN_TEST(test_cmd_logout_bad_frame_preserves_session);
    RUN_TEST(test_cmd_logout_nominal);
    RUN_TEST(test_cmd_logout_unknown_and_double_logout);

    return UNITY_END();
}
