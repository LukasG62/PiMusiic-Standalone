#include "pi2iserv/commands/cmd_echo.h"

#include <stddef.h>
#include <stdint.h>

#include "shared/inet/data.h"

void cmd_echo_handle_client(session_t *client, void *userData) {
    if (!client) return;
    (void)userData;

    uint8_t buffer[CMD_ECHO_BUFFER_SIZE];
    size_t received = 0;
    inet_err_t err = data_recv(client, buffer, sizeof(buffer), &received);
    if ((err == INET_OK || err == INET_ERR_CLOSED) && received > 0) {
        data_send(client, buffer, received);
    }
}
