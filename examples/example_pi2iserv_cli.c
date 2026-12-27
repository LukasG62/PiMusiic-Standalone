#include <ctype.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "shared/core/config.h"
#include "shared/inet/mpp.h"
#include "shared/inet/session.h"

#define CLI_LINE_BUFFER_SIZE 4096U
#define CLI_DEFAULT_CFG_PRIMARY "data/pi2iserv.ini"
#define CLI_DEFAULT_CFG_FALLBACK "examples/data/pi2iserv.ini"

#define ANSI_RESET "\033[0m"
#define ANSI_BOLD "\033[1m"
#define ANSI_DIM "\033[2m"
#define ANSI_CYAN "\033[36m"
#define ANSI_GREEN "\033[32m"
#define ANSI_RED "\033[31m"
#define ANSI_YELLOW "\033[33m"

typedef void (*cli_cmd_fn)(const config_network_t *netCfg, const char *args);

typedef struct {
    const char *name;
    const char *usage;
    const char *description;
    bool isServerCmd;
    cli_cmd_fn execute;
} cli_command_t;

static bool s_useColor = false;

static const char *color(const char *code) {
    return s_useColor ? code : "";
}

static void print_error(const char *fmt, ...) {
    va_list args;
    printf("%s%s[ERR]%s ", color(ANSI_BOLD), color(ANSI_RED), color(ANSI_RESET));
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);
    putchar('\n');
}

static void print_reply(const char *data, size_t len) {
    printf("%s%s<<%s %.*s\n", color(ANSI_BOLD), color(ANSI_GREEN), color(ANSI_RESET), (int)len, data);
}

static void print_banner(const config_network_t *netCfg, const char *configPath) {
    printf("%s%sPi2iServ CLI%s %s(%s:%u | %s)%s\n",
           color(ANSI_BOLD), color(ANSI_CYAN), color(ANSI_RESET),
           color(ANSI_DIM), netCfg->server_ip, netCfg->server_port, configPath, color(ANSI_RESET));
}

static char *trim_whitespace(char *str) {
    if (!str) return NULL;
    while (*str && isspace((unsigned char)*str)) {
        str++;
    }
    size_t len = strlen(str);
    while (len > 0 && isspace((unsigned char)str[len - 1])) {
        str[--len] = '\0';
    }
    return str;
}

static bool cli_exchange(const config_network_t *netCfg, const mpp_request_t *req, mpp_response_t *outResp) {
    if (outResp) memset(outResp, 0, sizeof(*outResp));
    if (!netCfg || !req || !outResp) return false;

    session_t *session = NULL;
    inet_err_t connErr = session_connect(netCfg->server_ip, netCfg->server_port, &session);
    if (connErr != INET_OK) {
        print_error("Connect failed: %s", inet_strerror(connErr));
        return false;
    }

    bool ok = false;
    mpp_err_t mppErr = mpp_send_request(session, req);
    if (mppErr != MPP_OK) {
        print_error("Send failed: %s", mpp_strerror(mppErr));
        goto cleanup;
    }

    mppErr = mpp_recv_response(session, outResp);
    if (mppErr != MPP_OK) {
        print_error("Receive failed: %s", mpp_strerror(mppErr));
        goto cleanup;
    }

    ok = true;

cleanup:
    session_destroy(session);
    return ok;
}

static void cmd_ping(const config_network_t *netCfg, const char *args) {
    if (!netCfg) return;
    if (args && args[0] != '\0') {
        print_error("Usage: PING");
        return;
    }

    mpp_request_t req = {0};
    req.opCode = MPP_OP_PING;

    mpp_response_t resp = {0};
    if (cli_exchange(netCfg, &req, &resp)) {
        if (resp.status == MPP_STATUS_OK) {
            char msg[64];
            int n = snprintf(msg, sizeof(msg), "%s (0x%02X)", mpp_status_to_str(resp.status), (unsigned)resp.status);
            if (n > 0) print_reply(msg, (size_t)n);
        } else {
            print_error("%s (0x%02X)", mpp_status_to_str(resp.status), (unsigned)resp.status);
        }
    }
    mpp_response_destroy(&resp);
}

/**
 * @brief Envoie une requête MPP REGISTER pour créer un compte utilisateur
 * @param netCfg Configuration réseau du serveur
 * @param args Chaîne d'arguments "username, password"
 */
static void cmd_register(const config_network_t *netCfg, const char *args) {
    if (!netCfg) return;
    if (!args || args[0] == '\0') {
        print_error("Usage: REGISTER(username, password)");
        return;
    }

    char argBuf[CLI_LINE_BUFFER_SIZE];
    uint8_t body[512];
    memset(body, 0, sizeof(body));
    strncpy(argBuf, args, sizeof(argBuf) - 1);
    argBuf[sizeof(argBuf) - 1] = '\0';

    char *comma = strchr(argBuf, ',');
    if (!comma) {
        print_error("Usage: REGISTER(username, password)");
        goto cleanup;
    }
    *comma = '\0';

    char *user = trim_whitespace(argBuf);
    char *pass = trim_whitespace(comma + 1);
    size_t userLen = strlen(user);
    size_t passLen = strlen(pass);

    if (userLen == 0 || userLen > UINT8_MAX || passLen == 0 || passLen > UINT8_MAX) {
        print_error("Usage: REGISTER(username, password)");
        goto cleanup;
    }

    mpp_writer_t writer;
    mpp_writer_init(&writer, body, sizeof(body));
    if (mpp_write_str8(&writer, user, userLen) != MPP_OK ||
        mpp_write_str8(&writer, pass, passLen) != MPP_OK) {
        print_error("Failed to encode REGISTER payload");
        goto cleanup;
    }

    mpp_request_t req = {0};
    req.opCode = MPP_OP_REGISTER;
    req.body = body;
    req.bodyLen = (uint32_t)writer.offset;

    mpp_response_t resp = {0};
    if (cli_exchange(netCfg, &req, &resp)) {
        if (resp.status == MPP_STATUS_CREATED) {
            char msg[64];
            int n = snprintf(msg, sizeof(msg), "%s (0x%02X)", mpp_status_to_str(resp.status), (unsigned)resp.status);
            if (n > 0) print_reply(msg, (size_t)n);
        } else {
            print_error("%s (0x%02X)", mpp_status_to_str(resp.status), (unsigned)resp.status);
        }
    }
    mpp_response_destroy(&resp);

cleanup:
    memset(argBuf, 0, sizeof(argBuf));
    memset(body, 0, sizeof(body));
}

static void cmd_help(const config_network_t *netCfg, const char *args);

static const cli_command_t s_commands[] = {
    {"PING", "PING", "Check server availability", true, cmd_ping},
    {"REGISTER", "REGISTER(user, pass)", "Create a new user account", true, cmd_register},
    {"HELP", "HELP", "Display available commands", false, cmd_help},
    {"QUIT", "QUIT", "Exit the CLI", false, NULL},
    {"EXIT", "EXIT", "Exit the CLI", false, NULL}
};

static const size_t s_commandCount = sizeof(s_commands) / sizeof(s_commands[0]);

static void print_help_section(const char *title, bool serverCmds) {
    printf("%s%s%s%s\n", color(ANSI_BOLD), color(ANSI_YELLOW), title, color(ANSI_RESET));
    for (size_t i = 0; i < s_commandCount; i++) {
        if (s_commands[i].isServerCmd != serverCmds) continue;
        printf("  %s%-22s%s %s\n", color(ANSI_CYAN), s_commands[i].usage, color(ANSI_RESET), s_commands[i].description);
    }
}

static void cmd_help(const config_network_t *netCfg, const char *args) {
    (void)netCfg;
    (void)args;
    print_help_section("Server requests:", true);
    print_help_section("Local commands:", false);
}

static const cli_command_t *find_command(const char *name) {
    if (!name) return NULL;
    for (size_t i = 0; i < s_commandCount; i++) {
        if (strcasecmp(s_commands[i].name, name) == 0) return &s_commands[i];
    }
    return NULL;
}

static bool parse_line(char *line, char **outName, char **outArgs) {
    *outName = NULL;
    *outArgs = NULL;

    char *openParen = strchr(line, '(');
    if (!openParen) {
        *outName = line;
        return true;
    }

    size_t len = strlen(line);
    if (len == 0 || line[len - 1] != ')') return false;

    *openParen = '\0';
    line[len - 1] = '\0';

    char *name = trim_whitespace(line);
    if (name[0] == '\0') return false;

    *outName = name;
    *outArgs = openParen + 1;
    return true;
}

static const char *resolve_config_path(int argc, char *argv[]) {
    if (argc > 1) {
        const char *configPath = NULL;
        if (!config_parse_args(argc, argv, &configPath)) {
            fprintf(stderr, "Usage: %s [-c|--config <config.ini>]\n", argv[0]);
            return NULL;
        }
        return configPath;
    }

    if (access(CLI_DEFAULT_CFG_PRIMARY, R_OK) == 0) return CLI_DEFAULT_CFG_PRIMARY;
    if (access(CLI_DEFAULT_CFG_FALLBACK, R_OK) == 0) return CLI_DEFAULT_CFG_FALLBACK;
    return CLI_DEFAULT_CFG_PRIMARY;
}

int main(int argc, char *argv[]) {
    const char *configPath = resolve_config_path(argc, argv);
    if (!configPath) return EXIT_FAILURE;

    config_common_t commonCfg;
    config_error_t cfgErr = (config_error_t)config_parse_file(configPath, &commonCfg, NULL, NULL);
    if (cfgErr != CONFIG_SUCCESS) {
        config_log_error(cfgErr, configPath);
        return EXIT_FAILURE;
    }

    s_useColor = isatty(STDOUT_FILENO) != 0;
    print_banner(&commonCfg.network, configPath);

    char lineBuf[CLI_LINE_BUFFER_SIZE];
    while (true) {
        printf("%s%s>>%s ", color(ANSI_BOLD), color(ANSI_CYAN), color(ANSI_RESET));
        fflush(stdout);

        if (!fgets(lineBuf, sizeof(lineBuf), stdin)) {
            putchar('\n');
            break;
        }

        char *line = trim_whitespace(lineBuf);
        if (line[0] == '\0') continue;

        char *cmdName = NULL;
        char *cmdArgs = NULL;
        if (!parse_line(line, &cmdName, &cmdArgs)) {
            print_error("Syntax error: expected REQUEST(params)");
            continue;
        }

        const cli_command_t *cmd = find_command(cmdName);
        if (!cmd) {
            print_error("Unknown command '%s' (type HELP)", cmdName);
            continue;
        }

        if (!cmd->execute) break;
        cmd->execute(&commonCfg.network, cmdArgs);
    }

    return EXIT_SUCCESS;
}
