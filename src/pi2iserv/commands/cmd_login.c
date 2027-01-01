#include "pi2iserv/commands/cmd_login.h"

#include <sodium.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "pi2iserv/db/db_user.h"

#include "pi2iserv/commands/cmd_context.h"

#define CMD_LOGIN_RESP_BODY_SIZE (MPP_TOKEN_SIZE + 4U)

mpp_status_t cmd_login_handle(const mpp_request_t *req, mpp_response_t *resp, int64_t authUserId, void *userData) {
    (void)authUserId;
    const cmd_context_t *ctx = (const cmd_context_t *)userData;
    if (!req || !resp || !ctx || !ctx->db || !ctx->sessions) return MPP_STATUS_INTERNAL_ERROR;
    if (sodium_init() < 0) return MPP_STATUS_INTERNAL_ERROR;

    char username[DB_USER_USERNAME_MAX + 1] = {0};
    char password[DB_USER_PASSWORD_MAX + 1] = {0};
    db_user_t user;
    memset(&user, 0, sizeof(user));
    uint8_t token[MPP_TOKEN_SIZE] = {0};
    uint32_t ttl = 0;
    size_t userLen = 0;
    size_t passLen = 0;
    mpp_status_t status = MPP_STATUS_INTERNAL_ERROR;

    mpp_reader_t reader;
    mpp_reader_init(&reader, req->body, req->bodyLen);

    if (mpp_read_str8(&reader, username, sizeof(username), &userLen) != MPP_OK || userLen == 0) {
        status = MPP_STATUS_BAD_FRAME;
        goto cleanup;
    }

    if (mpp_read_str8(&reader, password, sizeof(password), &passLen) != MPP_OK || passLen == 0) {
        status = MPP_STATUS_BAD_FRAME;
        goto cleanup;
    }

    if (mpp_reader_remaining(&reader) != 0) {
        status = MPP_STATUS_BAD_FRAME;
        goto cleanup;
    }

    db_err_t dbErr = db_user_find_by_username(ctx->db, username, &user);
    if (dbErr == DB_ERR_NOT_FOUND) {
        status = MPP_STATUS_INVALID_CREDENTIALS;
        goto cleanup;
    }
    if (dbErr != DB_OK) {
        status = MPP_STATUS_INTERNAL_ERROR;
        goto cleanup;
    }

    int verifyRc = crypto_pwhash_str_verify(user.password, password, (unsigned long long)passLen);
    sodium_memzero(password, sizeof(password));
    sodium_memzero(user.password, sizeof(user.password));
    if (verifyRc != 0) {
        status = MPP_STATUS_INVALID_CREDENTIALS;
        goto cleanup;
    }

    session_store_err_t sessErr = session_store_issue(ctx->sessions, user.id, token, &ttl);
    if (sessErr != SESSION_STORE_OK) {
        status = MPP_STATUS_INTERNAL_ERROR;
        goto cleanup;
    }

    uint8_t *respBody = malloc(CMD_LOGIN_RESP_BODY_SIZE);
    if (!respBody) {
        session_store_revoke(ctx->sessions, token);
        status = MPP_STATUS_INTERNAL_ERROR;
        goto cleanup;
    }

    mpp_writer_t writer;
    mpp_writer_init(&writer, respBody, CMD_LOGIN_RESP_BODY_SIZE);
    if (mpp_write_bytes(&writer, token, MPP_TOKEN_SIZE) != MPP_OK ||
        mpp_write_u32(&writer, ttl) != MPP_OK) {
        sodium_memzero(respBody, CMD_LOGIN_RESP_BODY_SIZE);
        free(respBody);
        session_store_revoke(ctx->sessions, token);
        status = MPP_STATUS_INTERNAL_ERROR;
        goto cleanup;
    }

    resp->body = respBody;
    resp->bodyLen = CMD_LOGIN_RESP_BODY_SIZE;
    status = MPP_STATUS_OK;

cleanup:
    sodium_memzero(password, sizeof(password));
    sodium_memzero(&user, sizeof(user));
    sodium_memzero(token, sizeof(token));
    return status;
}
