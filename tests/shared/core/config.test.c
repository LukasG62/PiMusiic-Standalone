/**
 * @file config.test.c
 * @brief Tests unitaires pour le module de configuration
 */

#include "unity.h"
#include "shared/core/config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define TEMP_CONFIG_FILE "/tmp/test_pimusiic_config.ini"

typedef struct {
    int buffer_size;
    char sample_rate[32];
    int custom_flags;
} test_app_config_t;

typedef struct {
    int callCount;
    int standardSectionCalls;
    char appPool[32];
    char dbPath[64];
    char customVal[32];
} test_multi_section_t;

/**
 * @brief Callback de test vérifiant le routage multi-sections et l'exclusion des sections standard
 * @param section Nom de la section INI
 * @param key Clé INI
 * @param value Valeur INI
 * @param app_config Contexte test_multi_section_t
 */
static void test_multi_section_parser(const char *section, const char *key, const char *value, void *app_config) {
    test_multi_section_t *ctx = (test_multi_section_t *)app_config;
    ctx->callCount++;

    if (strcasecmp(section, "Network") == 0 || strcasecmp(section, "Logging") == 0) {
        ctx->standardSectionCalls++;
    } else if (strcasecmp(section, "Application") == 0 && strcmp(key, "thread_pool") == 0) {
        strncpy(ctx->appPool, value, sizeof(ctx->appPool) - 1);
        ctx->appPool[sizeof(ctx->appPool) - 1] = '\0';
    } else if (strcasecmp(section, "Database") == 0 && strcmp(key, "path") == 0) {
        strncpy(ctx->dbPath, value, sizeof(ctx->dbPath) - 1);
        ctx->dbPath[sizeof(ctx->dbPath) - 1] = '\0';
    } else if (strcasecmp(section, "Custom") == 0 && strcmp(key, "mode") == 0) {
        strncpy(ctx->customVal, value, sizeof(ctx->customVal) - 1);
        ctx->customVal[sizeof(ctx->customVal) - 1] = '\0';
    }
}

static void test_app_parser(const char* section, const char* key, const char* value, void* app_config) {
    (void)section;
    test_app_config_t* cfg = (test_app_config_t*)app_config;
    if (strcasecmp(key, "buffer_size") == 0) {
        cfg->buffer_size = atoi(value);
    } else if (strcasecmp(key, "sample_rate") == 0) {
        strncpy(cfg->sample_rate, value, sizeof(cfg->sample_rate) - 1);
        cfg->sample_rate[sizeof(cfg->sample_rate) - 1] = '\0';
    } else if (strcasecmp(key, "flags") == 0) {
        cfg->custom_flags = atoi(value);
    }
}

void setUp(void) {
    unlink(TEMP_CONFIG_FILE);
}

void tearDown(void) {
    unlink(TEMP_CONFIG_FILE);
}

/**
 * @brief Test de l'initialisation des valeurs par défaut avec un nom d'application personnalisé
 */
void test_config_init_defaults_custom_app(void) {
    config_common_t common;
    config_init_defaults(&common, "pi2iserv");

    TEST_ASSERT_EQUAL_STRING("INFO", common.logging.level);
    TEST_ASSERT_EQUAL_STRING("pi2iserv.log", common.logging.file_path);
    TEST_ASSERT_EQUAL_UINT16(0, common.network.server_port);
    TEST_ASSERT_EQUAL_STRING("", common.network.server_ip);
}

/**
 * @brief Test de l'initialisation des valeurs par défaut avec app_name NULL
 */
void test_config_init_defaults_null_app(void) {
    config_common_t common;
    config_init_defaults(&common, NULL);

    TEST_ASSERT_EQUAL_STRING("INFO", common.logging.level);
    TEST_ASSERT_NOT_NULL(strstr(common.logging.file_path, ".log"));
}

/**
 * @brief Test des pointeurs NULL passés aux fonctions de parsing
 */
void test_config_null_params(void) {
    config_common_t common;

    TEST_ASSERT_EQUAL(CONFIG_ERR_NULL_PARAM, config_parse_file(NULL, &common, NULL, NULL));
    TEST_ASSERT_EQUAL(CONFIG_ERR_NULL_PARAM, config_parse_file("test.ini", NULL, NULL, NULL));

    TEST_ASSERT_EQUAL(CONFIG_ERR_NULL_PARAM, config_parse_string(NULL, &common, NULL, NULL));
    TEST_ASSERT_EQUAL(CONFIG_ERR_NULL_PARAM, config_parse_string("[Network]\n", NULL, NULL, NULL));
}

/**
 * @brief Test de tentative de lecture d'un fichier inexistant
 */
void test_config_file_not_found(void) {
    config_common_t common;
    int ret = config_parse_file("/tmp/fichier_totalement_inexistant_12345.ini", &common, NULL, NULL);

    TEST_ASSERT_EQUAL(CONFIG_ERR_FILE_NOT_FOUND, ret);
    TEST_ASSERT_NOT_NULL(config_get_last_error());
}

/**
 * @brief Test de parsing valide avec uniquement les champs obligatoires
 */
void test_config_valid_minimal(void) {
    const char* ini = 
        "[Network]\n"
        "server_ip = 192.168.1.100\n"
        "server_port = 5555\n";

    config_common_t common;
    int ret = config_parse_string(ini, &common, NULL, NULL);

    TEST_ASSERT_EQUAL(CONFIG_SUCCESS, ret);
    TEST_ASSERT_EQUAL_STRING("192.168.1.100", common.network.server_ip);
    TEST_ASSERT_EQUAL_UINT16(5555, common.network.server_port);
    TEST_ASSERT_EQUAL_STRING("INFO", common.logging.level);
    TEST_ASSERT_NOT_NULL(strstr(common.logging.file_path, ".log"));
}

/**
 * @brief Test de parsing complet avec surcharge des clés optionnelles log_level et file
 */
void test_config_valid_full(void) {
    const char* ini = 
        "[Network]\n"
        "server_ip = 127.0.0.1\n"
        "server_port = 8080\n"
        "\n"
        "[Logging]\n"
        "level = DEBUG\n"
        "file = /tmp/custom_app.log\n";

    config_common_t common;
    int ret = config_parse_string(ini, &common, NULL, NULL);

    TEST_ASSERT_EQUAL(CONFIG_SUCCESS, ret);
    TEST_ASSERT_EQUAL_STRING("127.0.0.1", common.network.server_ip);
    TEST_ASSERT_EQUAL_UINT16(8080, common.network.server_port);
    TEST_ASSERT_EQUAL_STRING("DEBUG", common.logging.level);
    TEST_ASSERT_EQUAL_STRING("/tmp/custom_app.log", common.logging.file_path);
}

/**
 * @brief Test de parsing avec absence de server_ip
 */
void test_config_missing_server_ip(void) {
    const char* ini = 
        "[Network]\n"
        "server_port = 8080\n";

    config_common_t common;
    int ret = config_parse_string(ini, &common, NULL, NULL);

    TEST_ASSERT_EQUAL(CONFIG_ERR_MISSING_SERVER_IP, ret);
}

/**
 * @brief Test avec server_ip vide
 */
void test_config_empty_server_ip(void) {
    const char* ini = 
        "[Network]\n"
        "server_ip =   \n"
        "server_port = 8080\n";

    config_common_t common;
    int ret = config_parse_string(ini, &common, NULL, NULL);

    TEST_ASSERT_EQUAL(CONFIG_ERR_MISSING_SERVER_IP, ret);
}

/**
 * @brief Test de parsing avec absence de server_port
 */
void test_config_missing_server_port(void) {
    const char* ini = 
        "[Network]\n"
        "server_ip = 127.0.0.1\n";

    config_common_t common;
    int ret = config_parse_string(ini, &common, NULL, NULL);

    TEST_ASSERT_EQUAL(CONFIG_ERR_MISSING_SERVER_PORT, ret);
}

/**
 * @brief Test de ports réseau invalides (texte, hors plage, 0)
 */
void test_config_invalid_ports(void) {
    config_common_t common;

    const char* ini_nan = 
        "[Network]\n"
        "server_ip = 127.0.0.1\n"
        "server_port = not_a_number\n";
    TEST_ASSERT_EQUAL(CONFIG_ERR_INVALID_PORT, config_parse_string(ini_nan, &common, NULL, NULL));

    const char* ini_zero = 
        "[Network]\n"
        "server_ip = 127.0.0.1\n"
        "server_port = 0\n";
    TEST_ASSERT_EQUAL(CONFIG_ERR_INVALID_PORT, config_parse_string(ini_zero, &common, NULL, NULL));

    const char* ini_too_high = 
        "[Network]\n"
        "server_ip = 127.0.0.1\n"
        "server_port = 70000\n";
    TEST_ASSERT_EQUAL(CONFIG_ERR_INVALID_PORT, config_parse_string(ini_too_high, &common, NULL, NULL));
}

/**
 * @brief Test de syntaxe INI invalide
 */
void test_config_syntax_error(void) {
    const char* ini = 
        "[Network]\n"
        "server_ip = 127.0.0.1\n"
        "cle_sans_signe_egal_ni_deux_points\n"
        "server_port = 8080\n";

    config_common_t common;
    int ret = config_parse_string(ini, &common, NULL, NULL);

    TEST_ASSERT_EQUAL(CONFIG_ERR_SYNTAX, ret);
}

/**
 * @brief Test du callback spécifique pour la section [Application]
 */
void test_config_application_callback(void) {
    const char* ini = 
        "[Network]\n"
        "server_ip = 127.0.0.1\n"
        "server_port = 9000\n"
        "\n"
        "[Application]\n"
        "buffer_size = 2048\n"
        "sample_rate = 48000\n"
        "flags = 7\n";

    config_common_t common;
    test_app_config_t app_cfg = {0};

    int ret = config_parse_string(ini, &common, &app_cfg, test_app_parser);

    TEST_ASSERT_EQUAL(CONFIG_SUCCESS, ret);
    TEST_ASSERT_EQUAL_INT(2048, app_cfg.buffer_size);
    TEST_ASSERT_EQUAL_STRING("48000", app_cfg.sample_rate);
    TEST_ASSERT_EQUAL_INT(7, app_cfg.custom_flags);
}

/**
 * @brief Test de parsing direct depuis un fichier physique sur disque
 */
void test_config_from_file_on_disk(void) {
    FILE* f = fopen(TEMP_CONFIG_FILE, "w");
    TEST_ASSERT_NOT_NULL(f);
    fprintf(f, "[Network]\n");
    fprintf(f, "server_ip = localhost\n");
    fprintf(f, "server_port = 3000\n");
    fprintf(f, "[Logging]\n");
    fprintf(f, "level = WARNING\n");
    fprintf(f, "file = server.log\n");
    fclose(f);

    config_common_t common;
    int ret = config_parse_file(TEMP_CONFIG_FILE, &common, NULL, NULL);

    TEST_ASSERT_EQUAL(CONFIG_SUCCESS, ret);
    TEST_ASSERT_EQUAL_STRING("localhost", common.network.server_ip);
    TEST_ASSERT_EQUAL_UINT16(3000, common.network.server_port);
    TEST_ASSERT_EQUAL_STRING("WARNING", common.logging.level);
    TEST_ASSERT_EQUAL_STRING("server.log", common.logging.file_path);
}

/**
 * @brief Test des chaînes de description d'erreur
 */
void test_config_error_to_string(void) {
    TEST_ASSERT_NOT_NULL(config_strerror(CONFIG_SUCCESS));
    TEST_ASSERT_NOT_NULL(config_strerror(CONFIG_ERR_NULL_PARAM));
    TEST_ASSERT_NOT_NULL(config_strerror(CONFIG_ERR_FILE_NOT_FOUND));
    TEST_ASSERT_NOT_NULL(config_strerror(CONFIG_ERR_SYNTAX));
    TEST_ASSERT_NOT_NULL(config_strerror(CONFIG_ERR_MISSING_SERVER_IP));
    TEST_ASSERT_NOT_NULL(config_strerror(CONFIG_ERR_MISSING_SERVER_PORT));
    TEST_ASSERT_NOT_NULL(config_strerror(CONFIG_ERR_INVALID_PORT));
    TEST_ASSERT_NOT_NULL(config_strerror(CONFIG_ERR_INVALID_LOG_LEVEL));
}

/**
 * @brief Vérifie le parsing et les cas d'erreur / NULL de config_parse_args.
 */
void test_config_parse_args(void) {
    const char *configPath = NULL;
    char arg0[] = "pimusiic";
    char argShort[] = "-c";
    char argLong[] = "--config";
    char argEq[] = "--config=config.ini";
    char argEqEmpty[] = "--config=";
    char argFile[] = "config.ini";
    char argFile2[] = "other.ini";
    char argUnknown[] = "-x";
    char argEmpty[] = "";
    char argExtra[] = "extra";

    char *shortArgv[] = {arg0, argShort, argFile, NULL};
    TEST_ASSERT_TRUE(config_parse_args(3, shortArgv, &configPath));
    TEST_ASSERT_NOT_NULL(configPath);
    TEST_ASSERT_EQUAL_STRING("config.ini", configPath);

    configPath = NULL;
    char *longArgv[] = {arg0, argLong, argFile, NULL};
    TEST_ASSERT_TRUE(config_parse_args(3, longArgv, &configPath));
    TEST_ASSERT_NOT_NULL(configPath);
    TEST_ASSERT_EQUAL_STRING("config.ini", configPath);

    configPath = NULL;
    char *eqArgv[] = {arg0, argEq, NULL};
    TEST_ASSERT_TRUE(config_parse_args(2, eqArgv, &configPath));
    TEST_ASSERT_NOT_NULL(configPath);
    TEST_ASSERT_EQUAL_STRING("config.ini", configPath);

    char *eqEmptyArgv[] = {arg0, argEqEmpty, NULL};
    TEST_ASSERT_FALSE(config_parse_args(2, eqEmptyArgv, &configPath));
    TEST_ASSERT_NULL(configPath);

    char *missingLongValArgv[] = {arg0, argLong, NULL};
    TEST_ASSERT_FALSE(config_parse_args(2, missingLongValArgv, &configPath));
    TEST_ASSERT_NULL(configPath);

    char *missingShortValArgv[] = {arg0, argShort, NULL};
    TEST_ASSERT_FALSE(config_parse_args(2, missingShortValArgv, &configPath));
    TEST_ASSERT_NULL(configPath);

    char *duplicateArgv[] = {arg0, argShort, argFile, argLong, argFile2, NULL};
    TEST_ASSERT_FALSE(config_parse_args(5, duplicateArgv, &configPath));
    TEST_ASSERT_NULL(configPath);

    char *extraArgv[] = {arg0, argShort, argFile, argExtra, NULL};
    TEST_ASSERT_FALSE(config_parse_args(4, extraArgv, &configPath));
    TEST_ASSERT_NULL(configPath);

    char *noOptionArgv[] = {arg0, argFile, NULL};
    TEST_ASSERT_FALSE(config_parse_args(2, noOptionArgv, &configPath));
    TEST_ASSERT_NULL(configPath);

    char *unknownArgv[] = {arg0, argUnknown, argFile, NULL};
    TEST_ASSERT_FALSE(config_parse_args(3, unknownArgv, &configPath));
    TEST_ASSERT_NULL(configPath);

    char *emptyArgv[] = {arg0, argShort, argEmpty, NULL};
    TEST_ASSERT_FALSE(config_parse_args(3, emptyArgv, &configPath));
    TEST_ASSERT_NULL(configPath);

    TEST_ASSERT_FALSE(config_parse_args(1, shortArgv, &configPath));
    TEST_ASSERT_NULL(configPath);
    TEST_ASSERT_FALSE(config_parse_args(3, NULL, &configPath));
    TEST_ASSERT_NULL(configPath);
    TEST_ASSERT_FALSE(config_parse_args(3, shortArgv, NULL));
}

/**
 * @brief Vérifie le routage multi-sections au callback custom sans transmettre Network ni Logging
 */
void test_config_multi_section_callback(void) {
    const char *ini =
        "[Network]\n"
        "server_ip = 127.0.0.1\n"
        "server_port = 9000\n"
        "extra_net = ignored\n"
        "[Logging]\n"
        "level = DEBUG\n"
        "extra_log = ignored\n"
        "[Application]\n"
        "thread_pool = 6\n"
        "[Database]\n"
        "path = /tmp/test.db\n"
        "[Custom]\n"
        "mode = fast\n";

    config_common_t common;
    test_multi_section_t ctx = {0};

    TEST_ASSERT_EQUAL_INT(CONFIG_SUCCESS, config_parse_string(ini, &common, &ctx, test_multi_section_parser));
    TEST_ASSERT_EQUAL_INT(0, ctx.standardSectionCalls);
    TEST_ASSERT_EQUAL_INT(3, ctx.callCount);
    TEST_ASSERT_EQUAL_STRING("6", ctx.appPool);
    TEST_ASSERT_EQUAL_STRING("/tmp/test.db", ctx.dbPath);
    TEST_ASSERT_EQUAL_STRING("fast", ctx.customVal);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_config_init_defaults_custom_app);
    RUN_TEST(test_config_init_defaults_null_app);
    RUN_TEST(test_config_null_params);
    RUN_TEST(test_config_file_not_found);
    RUN_TEST(test_config_valid_minimal);
    RUN_TEST(test_config_valid_full);
    RUN_TEST(test_config_missing_server_ip);
    RUN_TEST(test_config_empty_server_ip);
    RUN_TEST(test_config_missing_server_port);
    RUN_TEST(test_config_invalid_ports);
    RUN_TEST(test_config_syntax_error);
    RUN_TEST(test_config_application_callback);
    RUN_TEST(test_config_from_file_on_disk);
    RUN_TEST(test_config_error_to_string);
    RUN_TEST(test_config_parse_args);
    RUN_TEST(test_config_multi_section_callback);

    return UNITY_END();
}
