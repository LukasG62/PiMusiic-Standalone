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
static bool s_hasToken = false;
static uint8_t s_token[MPP_TOKEN_SIZE] = {0};

/**
 * @brief Efface le token de session mémorisé localement
 */
static void clear_local_token(void) {
    memset(s_token, 0, sizeof(s_token));
    s_hasToken = false;
}

/**
 * @brief Convertit un caractère hexadécimal en sa valeur [0..15]
 * @param c Caractère ASCII
 * @return Valeur [0..15] ou -1 si invalide
 */
static int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/**
 * @brief Parse une chaîne hexadécimale de 32 caractères en token de 16 octets
 * @param hex Chaîne hexadécimale (préfixe 0x optionnel)
 * @param outToken Buffer destination de 16 octets
 * @return true si valide, false sinon
 */
static bool parse_token_hex(const char *hex, uint8_t outToken[MPP_TOKEN_SIZE]) {
    if (!hex || !outToken) return false;
    if (hex[0] == '0' && (hex[1] == 'x' || hex[1] == 'X')) hex += 2;
    if (strlen(hex) != MPP_TOKEN_SIZE * 2U) return false;

    uint8_t tmp[MPP_TOKEN_SIZE];
    for (size_t i = 0; i < MPP_TOKEN_SIZE; i++) {
        int hi = hex_nibble(hex[i * 2U]);
        int lo = hex_nibble(hex[i * 2U + 1U]);
        if (hi < 0 || lo < 0) return false;
        tmp[i] = (uint8_t)((hi << 4) | lo);
    }

    memcpy(outToken, tmp, MPP_TOKEN_SIZE);
    memset(tmp, 0, sizeof(tmp));
    return true;
}

/**
 * @brief Attache le token local courant à une requête MPP authentifiée
 * @param req Requête cible
 */
static void apply_auth_token(mpp_request_t *req) {
    if (!req) return;
    req->hasToken = s_hasToken;
    if (s_hasToken) memcpy(req->token, s_token, MPP_TOKEN_SIZE);
}

/**
 * @brief Formate un token binaire en chaîne hexadécimale minuscule
 * @param token Token source de 16 octets
 * @param outHex Buffer destination de 33 octets
 */
static void format_token_hex(const uint8_t token[MPP_TOKEN_SIZE], char outHex[MPP_TOKEN_SIZE * 2U + 1U]) {
    static const char hexDigits[] = "0123456789abcdef";
    for (size_t i = 0; i < MPP_TOKEN_SIZE; i++) {
        outHex[i * 2U] = hexDigits[(token[i] >> 4) & 0x0FU];
        outHex[i * 2U + 1U] = hexDigits[token[i] & 0x0FU];
    }
    outHex[MPP_TOKEN_SIZE * 2U] = '\0';
}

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

/**
 * @brief Envoie une requête MPP LOGIN, mémorise le token et affiche la réponse
 * @param netCfg Configuration réseau du serveur
 * @param args Chaîne d'arguments "username, password"
 */
static void cmd_login(const config_network_t *netCfg, const char *args) {
    if (!netCfg) return;
    if (!args || args[0] == '\0') {
        print_error("Usage: LOGIN(username, password)");
        return;
    }

    char argBuf[CLI_LINE_BUFFER_SIZE];
    uint8_t body[512];
    uint8_t token[MPP_TOKEN_SIZE];
    memset(body, 0, sizeof(body));
    memset(token, 0, sizeof(token));
    strncpy(argBuf, args, sizeof(argBuf) - 1);
    argBuf[sizeof(argBuf) - 1] = '\0';

    char *comma = strchr(argBuf, ',');
    if (!comma) {
        print_error("Usage: LOGIN(username, password)");
        goto cleanup;
    }
    *comma = '\0';

    char *user = trim_whitespace(argBuf);
    char *pass = trim_whitespace(comma + 1);
    size_t userLen = strlen(user);
    size_t passLen = strlen(pass);

    if (userLen == 0 || userLen > UINT8_MAX || passLen == 0 || passLen > UINT8_MAX) {
        print_error("Usage: LOGIN(username, password)");
        goto cleanup;
    }

    mpp_writer_t writer;
    mpp_writer_init(&writer, body, sizeof(body));
    if (mpp_write_str8(&writer, user, userLen) != MPP_OK ||
        mpp_write_str8(&writer, pass, passLen) != MPP_OK) {
        print_error("Failed to encode LOGIN payload");
        goto cleanup;
    }

    mpp_request_t req = {0};
    req.opCode = MPP_OP_LOGIN;
    req.body = body;
    req.bodyLen = (uint32_t)writer.offset;

    mpp_response_t resp = {0};
    if (cli_exchange(netCfg, &req, &resp)) {
        if (resp.status == MPP_STATUS_OK) {
            mpp_reader_t reader;
            mpp_reader_init(&reader, resp.body, resp.bodyLen);
            uint32_t ttl = 0;
            if (mpp_read_bytes(&reader, token, MPP_TOKEN_SIZE) != MPP_OK ||
                mpp_read_u32(&reader, &ttl) != MPP_OK ||
                mpp_reader_remaining(&reader) != 0) {
                print_error("Invalid LOGIN response payload");
            } else {
                memcpy(s_token, token, MPP_TOKEN_SIZE);
                s_hasToken = true;
                char tokenHex[MPP_TOKEN_SIZE * 2U + 1U];
                format_token_hex(token, tokenHex);
                char msg[128];
                int n = snprintf(msg, sizeof(msg), "%s (0x%02X) token=%s ttl=%us",
                                 mpp_status_to_str(resp.status), (unsigned)resp.status, tokenHex, ttl);
                if (n > 0) print_reply(msg, (size_t)n);
            }
        } else {
            print_error("%s (0x%02X)", mpp_status_to_str(resp.status), (unsigned)resp.status);
        }
    }
    mpp_response_destroy(&resp);

cleanup:
    memset(argBuf, 0, sizeof(argBuf));
    memset(body, 0, sizeof(body));
    memset(token, 0, sizeof(token));
}

/**
 * @brief Envoie une requête MPP LOGOUT avec le token courant
 * @param netCfg Configuration réseau du serveur
 * @param args Arguments (doit être vide)
 */
static void cmd_logout(const config_network_t *netCfg, const char *args) {
    if (!netCfg) return;
    if (args && args[0] != '\0') {
        print_error("Usage: LOGOUT");
        return;
    }

    mpp_request_t req = {0};
    req.opCode = MPP_OP_LOGOUT;
    apply_auth_token(&req);

    mpp_response_t resp = {0};
    if (cli_exchange(netCfg, &req, &resp)) {
        if (resp.status == MPP_STATUS_OK) {
            clear_local_token();
            char msg[64];
            int n = snprintf(msg, sizeof(msg), "%s (0x%02X)", mpp_status_to_str(resp.status), (unsigned)resp.status);
            if (n > 0) print_reply(msg, (size_t)n);
        } else {
            if (resp.status == MPP_STATUS_UNAUTHORIZED || resp.status == MPP_STATUS_TOKEN_EXPIRED) {
                clear_local_token();
            }
            print_error("%s (0x%02X)", mpp_status_to_str(resp.status), (unsigned)resp.status);
        }
    }
    mpp_response_destroy(&resp);
    memset(req.token, 0, sizeof(req.token));
}

/**
 * @brief Affiche, définit ou efface une variable locale de session (ex. SET TOKEN=<hex>)
 * @param netCfg Configuration réseau (inutilisée)
 * @param args Chaîne "KEY=VALUE" ou NULL pour afficher les variables
 */
static void cmd_set(const config_network_t *netCfg, const char *args) {
    (void)netCfg;
    if (!args || args[0] == '\0') {
        char msg[128];
        if (s_hasToken) {
            char tokenHex[MPP_TOKEN_SIZE * 2U + 1U];
            format_token_hex(s_token, tokenHex);
            int n = snprintf(msg, sizeof(msg), "TOKEN=%s", tokenHex);
            if (n > 0) print_reply(msg, (size_t)n);
        } else {
            const char *emptyMsg = "TOKEN=(none)";
            print_reply(emptyMsg, strlen(emptyMsg));
        }
        return;
    }

    char argBuf[CLI_LINE_BUFFER_SIZE];
    strncpy(argBuf, args, sizeof(argBuf) - 1);
    argBuf[sizeof(argBuf) - 1] = '\0';

    char *eq = strchr(argBuf, '=');
    if (!eq) {
        print_error("Usage: SET [TOKEN=<32-hex>]");
        memset(argBuf, 0, sizeof(argBuf));
        return;
    }
    *eq = '\0';

    char *key = trim_whitespace(argBuf);
    char *val = trim_whitespace(eq + 1);

    if (strcasecmp(key, "TOKEN") != 0) {
        print_error("Unknown variable '%s' (available: TOKEN)", key);
        memset(argBuf, 0, sizeof(argBuf));
        return;
    }

    if (val[0] == '\0') {
        clear_local_token();
        const char *clearedMsg = "TOKEN cleared";
        print_reply(clearedMsg, strlen(clearedMsg));
        memset(argBuf, 0, sizeof(argBuf));
        return;
    }

    uint8_t parsed[MPP_TOKEN_SIZE];
    if (!parse_token_hex(val, parsed)) {
        print_error("Invalid TOKEN: expected 32 hex characters (16 bytes)");
        memset(argBuf, 0, sizeof(argBuf));
        return;
    }

    memcpy(s_token, parsed, MPP_TOKEN_SIZE);
    s_hasToken = true;
    memset(parsed, 0, sizeof(parsed));
    memset(argBuf, 0, sizeof(argBuf));

    char tokenHex[MPP_TOKEN_SIZE * 2U + 1U];
    format_token_hex(s_token, tokenHex);
    char msg[128];
    int n = snprintf(msg, sizeof(msg), "TOKEN=%s", tokenHex);
    if (n > 0) print_reply(msg, (size_t)n);
}

static void cmd_help(const config_network_t *netCfg, const char *args);

static const cli_command_t s_commands[] = {
    {"PING", "PING", "Check server availability", true, cmd_ping},
    {"REGISTER", "REGISTER(user, pass)", "Create a new user account", true, cmd_register},
    {"LOGIN", "LOGIN(user, pass)", "Authenticate and store session token", true, cmd_login},
    {"LOGOUT", "LOGOUT", "Revoke the active session token", true, cmd_logout},
    {"SET", "SET [TOKEN=<hex>]", "Show, set or clear local variables", false, cmd_set},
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
    char *firstSpace = NULL;
    for (char *p = line; *p; p++) {
        if (isspace((unsigned char)*p)) {
            firstSpace = p;
            break;
        }
    }

    if (openParen && (!firstSpace || openParen < firstSpace)) {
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

    if (firstSpace) {
        *firstSpace = '\0';
        *outName = line;
        *outArgs = trim_whitespace(firstSpace + 1);
        return true;
    }

    *outName = line;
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

    clear_local_token();
    return EXIT_SUCCESS;
}
