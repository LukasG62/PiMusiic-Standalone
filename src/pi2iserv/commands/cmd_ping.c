#include "pi2iserv/commands/cmd_ping.h"

mpp_status_t cmd_ping_handle(const mpp_request_t *req, mpp_response_t *resp, int64_t authUserId, void *userData) {
    (void)authUserId;
    (void)userData;

    if (!req || !resp) return MPP_STATUS_INTERNAL_ERROR;
    if (req->bodyLen != 0) return MPP_STATUS_BAD_FRAME;

    resp->body = NULL;
    resp->bodyLen = 0;
    return MPP_STATUS_OK;
}
