/**
 * @file cmd_login.test.c
 * @brief Tests unitaires pour le handler MPP LOGIN de Pi2iServ
 */

#include "unity.h"
#include "pi2iserv/commands/cmd_context.h"
#include "pi2iserv/commands/cmd_login.h"
#include "pi2iserv/commands/cmd_register.h"
#include "pi2iserv/core/session_store.h"
#include "pi2iserv/db/db_core.h"
#include "pi2iserv/db/db_user.h"

#include <stdint.h>
#include <string.h>

typedef struct {
    uint64_t nowMs;
} mock_clock_t;

static db_t *s_db = NULL;
static session_store_t *s_sessions = NULL;
static cmd_context_t s_ctx;
static mock_clock_t s_clock;

/**
 * @brief Horloge mockée déterministe en millisecondes
 * @param userData Pointeur vers mock_clock_t
 * @return Horodatage courant en millisecondes
 */
static uint64_t mock_clock_now(void *userData) {
    const mock_clock_t *clk = (const mock_clock_t *)userData;
    return clk->nowMs;
}

/**
 * @brief Encode un payload username (str8) + password (str8)
 * @param user Nom d'utilisateur
 * @param pass Mot de passe
 * @param outBuf Buffer de sortie
 * @param outCap Capacité du buffer
 * @return Nombre d'octets écrits
 */
static uint32_t encode_credentials_payload(const char *user, const char *pass, uint8_t *outBuf, size_t outCap) {
    mpp_writer_t writer;
    mpp_writer_init(&writer, outBuf, outCap);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_write_str8(&writer, user, strlen(user)));
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_write_str8(&writer, pass, strlen(pass)));
    return (uint32_t)writer.offset;
}

/**
 * @brief Inscrit un compte utilisateur via cmd_register_handle
 * @param user Nom d'utilisateur
 * @param pass Mot de passe
 */
static void register_user(const char *user, const char *pass) {
    uint8_t body[128];
    uint32_t bodyLen = encode_credentials_payload(user, pass, body, sizeof(body));
    mpp_request_t req = {MPP_OP_REGISTER, false, {0}, body, bodyLen};
    mpp_response_t resp = {0};
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_CREATED, cmd_register_handle(&req, &resp, -1, &s_ctx));
    mpp_response_destroy(&resp);
}

/**
 * @brief Décode la réponse binaire LOGIN (TOKEN 16B + TTL u32)
 * @param resp Réponse MPP à décoder
 * @param outToken Buffer recevant le token
 * @param outTtl TTL décodé en sortie
 */
static void decode_login_response(const mpp_response_t *resp, uint8_t outToken[MPP_TOKEN_SIZE], uint32_t *outTtl) {
    TEST_ASSERT_NOT_NULL(resp->body);
    TEST_ASSERT_EQUAL_UINT32(MPP_TOKEN_SIZE + 4U, resp->bodyLen);

    mpp_reader_t reader;
    mpp_reader_init(&reader, resp->body, resp->bodyLen);
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_read_bytes(&reader, outToken, MPP_TOKEN_SIZE));
    TEST_ASSERT_EQUAL_INT(MPP_OK, mpp_read_u32(&reader, outTtl));
    TEST_ASSERT_EQUAL_UINT(0U, mpp_reader_remaining(&reader));
}

void setUp(void) {
    s_db = NULL;
    s_sessions = NULL;
    s_clock.nowMs = 10000ULL;

    TEST_ASSERT_EQUAL_INT(DB_OK, db_open(":memory:", &s_db));
    TEST_ASSERT_EQUAL_INT(DB_OK, db_migrate(s_db, PI2ISERV_MIGRATIONS_DIR, true));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_create(120, 3, &s_sessions));
    session_store_set_clock(s_sessions, mock_clock_now, &s_clock);

    s_ctx.db = s_db;
    s_ctx.sessions = s_sessions;
}

void tearDown(void) {
    session_store_destroy(s_sessions);
    s_sessions = NULL;
    db_close(s_db);
    s_db = NULL;
    s_ctx.db = NULL;
    s_ctx.sessions = NULL;
}

/**
 * @brief Vérifie les gardes NULL de cmd_login_handle
 */
void test_cmd_login_null_guards(void) {
    mpp_request_t req = {0};
    mpp_response_t resp = {0};
    cmd_context_t noDbCtx = {NULL, s_sessions};
    cmd_context_t noSessionsCtx = {s_db, NULL};

    TEST_ASSERT_EQUAL_INT(MPP_STATUS_INTERNAL_ERROR, cmd_login_handle(NULL, &resp, -1, &s_ctx));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_INTERNAL_ERROR, cmd_login_handle(&req, NULL, -1, &s_ctx));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_INTERNAL_ERROR, cmd_login_handle(&req, &resp, -1, NULL));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_INTERNAL_ERROR, cmd_login_handle(&req, &resp, -1, &noDbCtx));
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_INTERNAL_ERROR, cmd_login_handle(&req, &resp, -1, &noSessionsCtx));
    TEST_ASSERT_EQUAL_UINT(0U, session_store_count(s_sessions));
}

/**
 * @brief Vérifie le rejet des trames LOGIN malformées, vides ou excédentaires
 */
void test_cmd_login_bad_frames(void) {
    mpp_response_t resp = {0};

    mpp_request_t emptyReq = {MPP_OP_LOGIN, false, {0}, NULL, 0};
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_BAD_FRAME, cmd_login_handle(&emptyReq, &resp, -1, &s_ctx));
    TEST_ASSERT_NULL(resp.body);

    uint8_t singleField[] = {0x05, 'a', 'l', 'i', 'c', 'e'};
    mpp_request_t singleReq = {MPP_OP_LOGIN, false, {0}, singleField, sizeof(singleField)};
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_BAD_FRAME, cmd_login_handle(&singleReq, &resp, -1, &s_ctx));

    uint8_t truncatedField[] = {0x05, 'a', 'l', 'i', 'c', 'e', 0x06, 's', 'e'};
    mpp_request_t truncReq = {MPP_OP_LOGIN, false, {0}, truncatedField, sizeof(truncatedField)};
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_BAD_FRAME, cmd_login_handle(&truncReq, &resp, -1, &s_ctx));

    uint8_t emptyUser[64];
    uint32_t emptyUserLen = encode_credentials_payload("", "secret123", emptyUser, sizeof(emptyUser));
    mpp_request_t emptyUserReq = {MPP_OP_LOGIN, false, {0}, emptyUser, emptyUserLen};
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_BAD_FRAME, cmd_login_handle(&emptyUserReq, &resp, -1, &s_ctx));

    uint8_t emptyPass[64];
    uint32_t emptyPassLen = encode_credentials_payload("alice", "", emptyPass, sizeof(emptyPass));
    mpp_request_t emptyPassReq = {MPP_OP_LOGIN, false, {0}, emptyPass, emptyPassLen};
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_BAD_FRAME, cmd_login_handle(&emptyPassReq, &resp, -1, &s_ctx));

    uint8_t trailing[64];
    uint32_t trailingLen = encode_credentials_payload("alice", "secret123", trailing, sizeof(trailing));
    trailing[trailingLen++] = 0xAA;
    mpp_request_t trailingReq = {MPP_OP_LOGIN, false, {0}, trailing, trailingLen};
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_BAD_FRAME, cmd_login_handle(&trailingReq, &resp, -1, &s_ctx));

    TEST_ASSERT_NULL(resp.body);
    TEST_ASSERT_EQUAL_UINT32(0U, resp.bodyLen);
    TEST_ASSERT_EQUAL_UINT(0U, session_store_count(s_sessions));
}

/**
 * @brief Vérifie le rejet des identifiants invalides sans création de session
 */
void test_cmd_login_invalid_credentials(void) {
    uint8_t body[128];
    mpp_response_t resp = {0};

    uint32_t len = encode_credentials_payload("ghost", "secret123", body, sizeof(body));
    mpp_request_t unknownReq = {MPP_OP_LOGIN, false, {0}, body, len};
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_INVALID_CREDENTIALS, cmd_login_handle(&unknownReq, &resp, -1, &s_ctx));
    TEST_ASSERT_NULL(resp.body);
    TEST_ASSERT_EQUAL_UINT32(0U, resp.bodyLen);
    TEST_ASSERT_EQUAL_UINT(0U, session_store_count(s_sessions));

    register_user("alice", "secret123");

    len = encode_credentials_payload("alice", "wrongpass", body, sizeof(body));
    mpp_request_t badPassReq = {MPP_OP_LOGIN, false, {0}, body, len};
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_INVALID_CREDENTIALS, cmd_login_handle(&badPassReq, &resp, -1, &s_ctx));
    TEST_ASSERT_NULL(resp.body);
    TEST_ASSERT_EQUAL_UINT32(0U, resp.bodyLen);
    TEST_ASSERT_EQUAL_UINT(0U, session_store_count(s_sessions));
}

/**
 * @brief Vérifie la connexion nominale, le format de réponse (20B) et la validation du token
 */
void test_cmd_login_nominal(void) {
    register_user("alice", "secret123");

    db_user_t stored;
    TEST_ASSERT_EQUAL_INT(DB_OK, db_user_find_by_username(s_db, "alice", &stored));

    uint8_t body[128];
    uint32_t bodyLen = encode_credentials_payload("alice", "secret123", body, sizeof(body));
    mpp_request_t req = {MPP_OP_LOGIN, false, {0}, body, bodyLen};
    mpp_response_t resp = {0};

    TEST_ASSERT_EQUAL_INT(MPP_STATUS_OK, cmd_login_handle(&req, &resp, -1, &s_ctx));

    uint8_t token[MPP_TOKEN_SIZE] = {0};
    uint32_t ttl = 0;
    decode_login_response(&resp, token, &ttl);
    TEST_ASSERT_EQUAL_UINT32(120U, ttl);
    TEST_ASSERT_EQUAL_UINT(1U, session_store_count(s_sessions));

    int64_t uid = 0;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(s_sessions, token, false, &uid));
    TEST_ASSERT_EQUAL_INT64(stored.id, uid);

    mpp_response_destroy(&resp);
}

/**
 * @brief Vérifie la gestion multi-session via LOGIN et l'éviction LRU de la session la plus inactive
 */
void test_cmd_login_multi_session_lru_eviction(void) {
    register_user("alice", "secret123");

    db_user_t stored;
    TEST_ASSERT_EQUAL_INT(DB_OK, db_user_find_by_username(s_db, "alice", &stored));

    uint8_t body[128];
    uint32_t bodyLen = encode_credentials_payload("alice", "secret123", body, sizeof(body));
    mpp_request_t req = {MPP_OP_LOGIN, false, {0}, body, bodyLen};

    uint8_t tokens[4][MPP_TOKEN_SIZE];
    uint32_t ttl = 0;
    for (int i = 0; i < 3; i++) {
        s_clock.nowMs = 10000ULL + (uint64_t)i * 1000ULL;
        mpp_response_t resp = {0};
        TEST_ASSERT_EQUAL_INT(MPP_STATUS_OK, cmd_login_handle(&req, &resp, -1, &s_ctx));
        decode_login_response(&resp, tokens[i], &ttl);
        mpp_response_destroy(&resp);
    }

    int64_t uid = 0;
    s_clock.nowMs = 13000ULL;
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(s_sessions, tokens[0], true, &uid));
    TEST_ASSERT_EQUAL_INT64(stored.id, uid);

    s_clock.nowMs = 14000ULL;
    mpp_response_t resp4 = {0};
    TEST_ASSERT_EQUAL_INT(MPP_STATUS_OK, cmd_login_handle(&req, &resp4, -1, &s_ctx));
    decode_login_response(&resp4, tokens[3], &ttl);
    mpp_response_destroy(&resp4);

    TEST_ASSERT_EQUAL_UINT(3U, session_store_count(s_sessions));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_ERR_NOT_FOUND, session_store_validate(s_sessions, tokens[1], false, &uid));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(s_sessions, tokens[0], false, &uid));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(s_sessions, tokens[2], false, &uid));
    TEST_ASSERT_EQUAL_INT(SESSION_STORE_OK, session_store_validate(s_sessions, tokens[3], false, &uid));
}

/**
 * @brief Vérifie qu'une base de données non migrée renvoie MPP_STATUS_INTERNAL_ERROR sans émettre de session
 */
void test_cmd_login_unmigrated_db_internal_error(void) {
    db_t *rawDb = NULL;
    TEST_ASSERT_EQUAL_INT(DB_OK, db_open(":memory:", &rawDb));
    cmd_context_t rawCtx = {rawDb, s_sessions};

    uint8_t body[128];
    uint32_t bodyLen = encode_credentials_payload("alice", "secret123", body, sizeof(body));
    mpp_request_t req = {MPP_OP_LOGIN, false, {0}, body, bodyLen};
    mpp_response_t resp = {0};

    TEST_ASSERT_EQUAL_INT(MPP_STATUS_INTERNAL_ERROR, cmd_login_handle(&req, &resp, -1, &rawCtx));
    TEST_ASSERT_NULL(resp.body);
    TEST_ASSERT_EQUAL_UINT32(0U, resp.bodyLen);
    TEST_ASSERT_EQUAL_UINT(0U, session_store_count(s_sessions));

    db_close(rawDb);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_cmd_login_null_guards);
    RUN_TEST(test_cmd_login_bad_frames);
    RUN_TEST(test_cmd_login_invalid_credentials);
    RUN_TEST(test_cmd_login_nominal);
    RUN_TEST(test_cmd_login_multi_session_lru_eviction);
    RUN_TEST(test_cmd_login_unmigrated_db_internal_error);

    return UNITY_END();
}
