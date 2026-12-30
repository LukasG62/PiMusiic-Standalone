/**
 * @file cmd_register.test.c
 * @brief Tests unitaires pour le handler MPP REGISTER de Pi2iServ
 */

#include "unity.h"
#include "pi2iserv/commands/cmd_context.h"
#include "pi2iserv/commands/cmd_register.h"
#include "pi2iserv/db/db_core.h"
#include "pi2iserv/db/db_user.h"

#include <string.h>

static db_t *s_db = NULL;
static cmd_context_t s_ctx;

/**
 * @brief Encode un payload REGISTER (username str8 + password str8)
 * @param user Nom d'utilisateur
 * @param pass Mot de passe
 * @param outBuf Buffer de sortie
 * @param outCap Capacité du buffer
 * @return Nombre d'octets écrits
 */
static uint32_t encode_register_payload(const char *user, const char *pass, uint8_t *outBuf, size_t outCap) {
    mpp_writer_t writer;
    mpp_writer_init(&writer, outBuf, outCap);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_write_str8(&writer, user, strlen(user)));
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_write_str8(&writer, pass, strlen(pass)));
    return (uint32_t)writer.offset;
}

void setUp(void) {
    s_db = NULL;
    TEST_ASSERT_EQUAL_INT(DB_OK, db_open(":memory:", &s_db));
    TEST_ASSERT_EQUAL_INT(DB_OK, db_migrate(s_db, PI2ISERV_MIGRATIONS_DIR, true));
    s_ctx.db = s_db;
    s_ctx.sessions = NULL;
}

void tearDown(void) {
    db_close(s_db);
    s_db = NULL;
    s_ctx.db = NULL;
    s_ctx.sessions = NULL;
}

/**
 * @brief Vérifie les gardes NULL de cmd_register_handle
 */
void test_cmd_register_null_guards(void) {
    mpp_request_t req = {0};
    mpp_response_t resp = {0};
    cmd_context_t emptyCtx = {NULL, NULL};

    TEST_ASSERT_EQUAL_INT(MPP_STATUS_INTERNAL_ERROR, cmd_register_handle(NULL, &resp, -1, &s_ctx));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_INTERNAL_ERROR, cmd_register_handle(&req, NULL, -1, &s_ctx));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_INTERNAL_ERROR, cmd_register_handle(&req, &resp, -1, NULL));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_INTERNAL_ERROR, cmd_register_handle(&req, &resp, -1, &emptyCtx));
}

/**
 * @brief Vérifie le rejet des payloads malformés, vides ou comportant des octets excédentaires
 */
void test_cmd_register_bad_frames(void) {
    mpp_response_t resp = {0};

    mpp_request_t emptyReq = {MPP_OP_REGISTER, false, {0}, NULL, 0};
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_BAD_FRAME, cmd_register_handle(&emptyReq, &resp, -1, &s_ctx));

    uint8_t singleField[] = {0x03, 'b', 'o', 'b'};
    mpp_request_t singleReq = {MPP_OP_REGISTER, false, {0}, singleField, sizeof(singleField)};
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_BAD_FRAME, cmd_register_handle(&singleReq, &resp, -1, &s_ctx));

    uint8_t truncatedField[] = {0x03, 'b', 'o', 'b', 0x05, 'p', 'a'};
    mpp_request_t truncReq = {MPP_OP_REGISTER, false, {0}, truncatedField, sizeof(truncatedField)};
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_BAD_FRAME, cmd_register_handle(&truncReq, &resp, -1, &s_ctx));

    uint8_t emptyUser[64];
    uint32_t emptyUserLen = encode_register_payload("", "secret123", emptyUser, sizeof(emptyUser));
    mpp_request_t emptyUserReq = {MPP_OP_REGISTER, false, {0}, emptyUser, emptyUserLen};
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_BAD_FRAME, cmd_register_handle(&emptyUserReq, &resp, -1, &s_ctx));

    uint8_t emptyPass[64];
    uint32_t emptyPassLen = encode_register_payload("bob", "", emptyPass, sizeof(emptyPass));
    mpp_request_t emptyPassReq = {MPP_OP_REGISTER, false, {0}, emptyPass, emptyPassLen};
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_BAD_FRAME, cmd_register_handle(&emptyPassReq, &resp, -1, &s_ctx));

    uint8_t trailing[64];
    uint32_t trailingLen = encode_register_payload("bob", "secret123", trailing, sizeof(trailing));
    trailing[trailingLen++] = 0xFF;
    mpp_request_t trailingReq = {MPP_OP_REGISTER, false, {0}, trailing, trailingLen};
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_BAD_FRAME, cmd_register_handle(&trailingReq, &resp, -1, &s_ctx));
}

/**
 * @brief Vérifie la création nominale d'un utilisateur et le stockage d'un hash Argon2id
 */
void test_cmd_register_nominal_and_argon2id(void) {
    uint8_t body[128];
    uint32_t bodyLen = encode_register_payload("bob", "secret123", body, sizeof(body));
    mpp_request_t req = {MPP_OP_REGISTER, false, {0}, body, bodyLen};
    mpp_response_t resp = {0};

    TEST_ASSERT_EQUAL_INT(MPP_STATUS_CREATED, cmd_register_handle(&req, &resp, -1, &s_ctx));
    TEST_ASSERT_NULL(resp.body);
    TEST_ASSERT_EQUAL_UINT32(0, resp.bodyLen);

    db_user_t user;
    TEST_ASSERT_EQUAL_INT(DB_OK, db_user_find_by_username(s_db, "bob", &user));
    TEST_ASSERT_GREATER_THAN_INT64(0, user.id);
    TEST_ASSERT_EQUAL_STRING("bob", user.username);
    TEST_ASSERT_EQUAL_INT(0, strncmp(user.password, "$argon2id$", 10));
    TEST_ASSERT_TRUE(strcmp(user.password, "secret123") != 0);
}

/**
 * @brief Vérifie qu'une inscription en doublon renvoie MPP_STATUS_CONFLICT_USER
 */
void test_cmd_register_duplicate_conflict(void) {
    uint8_t body[128];
    uint32_t bodyLen = encode_register_payload("bob", "secret123", body, sizeof(body));
    mpp_request_t req = {MPP_OP_REGISTER, false, {0}, body, bodyLen};
    mpp_response_t resp = {0};

    TEST_ASSERT_EQUAL_INT(MPP_STATUS_CREATED, cmd_register_handle(&req, &resp, -1, &s_ctx));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_CONFLICT_USER, cmd_register_handle(&req, &resp, -1, &s_ctx));
}

/**
 * @brief Vérifie qu'une erreur SQLite (table absente) renvoie MPP_STATUS_INTERNAL_ERROR
 */
void test_cmd_register_unmigrated_db_internal_error(void) {
    db_t *rawDb = NULL;
    TEST_ASSERT_EQUAL_INT(DB_OK, db_open(":memory:", &rawDb));
    cmd_context_t rawCtx = {rawDb, NULL};

    uint8_t body[128];
    uint32_t bodyLen = encode_register_payload("bob", "secret123", body, sizeof(body));
    mpp_request_t req = {MPP_OP_REGISTER, false, {0}, body, bodyLen};
    mpp_response_t resp = {0};

    TEST_ASSERT_EQUAL_INT(MPP_STATUS_INTERNAL_ERROR, cmd_register_handle(&req, &resp, -1, &rawCtx));
    db_close(rawDb);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_cmd_register_null_guards);
    RUN_TEST(test_cmd_register_bad_frames);
    RUN_TEST(test_cmd_register_nominal_and_argon2id);
    RUN_TEST(test_cmd_register_duplicate_conflict);
    RUN_TEST(test_cmd_register_unmigrated_db_internal_error);

    return UNITY_END();
}
