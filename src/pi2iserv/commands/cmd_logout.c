#include "pi2iserv/commands/cmd_logout.h"

#include "pi2iserv/commands/cmd_context.h"

mpp_status_t cmd_logout_handle(const mpp_request_t *req, mpp_response_t *resp, int64_t authUserId, void *userData) {
    (void)authUserId;
    const cmd_context_t *ctx = (const cmd_context_t *)userData;
    if (!req || !resp || !ctx || !ctx->sessions) return MPP_STATUS_INTERNAL_ERROR;
    if (!req->hasToken) return MPP_STATUS_UNAUTHORIZED;
    if (req->bodyLen != 0) return MPP_STATUS_BAD_FRAME;

    session_store_err_t err = session_store_revoke(ctx->sessions, req->token);
    if (err == SESSION_STORE_OK) {
        resp->body = NULL;
        resp->bodyLen = 0;
        return MPP_STATUS_OK;
    }
    if (err == SESSION_STORE_ERR_NOT_FOUND) return MPP_STATUS_UNAUTHORIZED;
    return MPP_STATUS_INTERNAL_ERROR;
}
