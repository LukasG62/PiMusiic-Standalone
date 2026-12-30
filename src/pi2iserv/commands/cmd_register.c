#include "pi2iserv/commands/cmd_register.h"

#include <sodium.h>
#include <stddef.h>

#include "pi2iserv/commands/cmd_context.h"
#include "pi2iserv/db/db_user.h"

_Static_assert(crypto_pwhash_STRBYTES <= DB_USER_PASSWORD_MAX + 1U, "Argon2id hash exceeds DB_USER_PASSWORD_MAX");

mpp_status_t cmd_register_handle(const mpp_request_t *req, mpp_response_t *resp, int64_t authUserId, void *userData) {
    (void)authUserId;
    const cmd_context_t *ctx = (const cmd_context_t *)userData;
    if (!req || !resp || !ctx || !ctx->db) return MPP_STATUS_INTERNAL_ERROR;
    if (sodium_init() < 0) return MPP_STATUS_INTERNAL_ERROR;

    char username[DB_USER_USERNAME_MAX + 1] = {0};
    char password[DB_USER_PASSWORD_MAX + 1] = {0};
    char hashedPassword[crypto_pwhash_STRBYTES] = {0};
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

    int hashRc = crypto_pwhash_str(hashedPassword, password, (unsigned long long)passLen, crypto_pwhash_OPSLIMIT_INTERACTIVE, crypto_pwhash_MEMLIMIT_INTERACTIVE);
    sodium_memzero(password, sizeof(password));
    if (hashRc != 0) {
        status = MPP_STATUS_INTERNAL_ERROR;
        goto cleanup;
    }

    db_err_t dbErr = db_user_create(ctx->db, username, hashedPassword, NULL);
    if (dbErr == DB_OK) {
        resp->body = NULL;
        resp->bodyLen = 0;
        status = MPP_STATUS_CREATED;
    } else if (dbErr == DB_ERR_CONFLICT) {
        status = MPP_STATUS_CONFLICT_USER;
    } else {
        status = MPP_STATUS_INTERNAL_ERROR;
    }

cleanup:
    sodium_memzero(password, sizeof(password));
    sodium_memzero(hashedPassword, sizeof(hashedPassword));
    return status;
}
