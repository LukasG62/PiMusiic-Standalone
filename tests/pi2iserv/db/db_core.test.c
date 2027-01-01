/**
 * @file db_core.test.c
 * @brief Tests unitaires pour le socle SQLite WAL et les migrations de Pi2iServ
 */

#include "unity.h"
#include "pi2iserv/db/db_core.h"
#include "pi2iserv/db/db_user.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define TEST_SQLITE_OK 0
#define TEST_SQLITE_ERROR 1
#define TEST_SQLITE_BUSY 5
#define TEST_SQLITE_LOCKED 6
#define TEST_SQLITE_NOMEM 7
#define TEST_SQLITE_IOERR 10
#define TEST_SQLITE_ROW 100
#define TEST_SQLITE_DONE 101
#define TEST_SQLITE_IOERR_READ 266
#define TEST_SQLITE_CONSTRAINT_FOREIGNKEY 787
#define TEST_SQLITE_CONSTRAINT_PRIMARYKEY 1555
#define TEST_SQLITE_CONSTRAINT_UNIQUE 2067

static db_t *s_db = NULL;
static char s_tmpDir[128] = "";

/**
 * @brief Supprime récursivement un répertoire temporaire de test
 * @param dirPath Chemin du répertoire à nettoyer
 */
static void remove_dir_recursive(const char *dirPath) {
    if (!dirPath || dirPath[0] == '\0') return;

    DIR *dir = opendir(dirPath);
    if (!dir) return;

    struct dirent *entry = NULL;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;

        char path[512];
        int n = snprintf(path, sizeof(path), "%s/%s", dirPath, entry->d_name);
        if (n <= 0 || (size_t)n >= sizeof(path)) continue;

        struct stat st;
        if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
            remove_dir_recursive(path);
        } else {
            unlink(path);
        }
    }

    closedir(dir);
    rmdir(dirPath);
}

/**
 * @brief Crée un répertoire temporaire unique nettoyé dans tearDown
 * @return Chemin du répertoire créé
 */
static const char *create_temp_dir(void) {
    snprintf(s_tmpDir, sizeof(s_tmpDir), "/tmp/test_pimusiic_db_XXXXXX");
    TEST_ASSERT_NOT_NULL(mkdtemp(s_tmpDir));
    return s_tmpDir;
}

/**
 * @brief Écrit un fichier brut (binaire-safe) dans le répertoire donné
 * @param dir Répertoire cible
 * @param name Nom du fichier
 * @param data Octets à écrire
 * @param len Longueur en octets
 */
static void write_file_bytes(const char *dir, const char *name, const char *data, size_t len) {
    char path[512];
    int n = snprintf(path, sizeof(path), "%s/%s", dir, name);
    TEST_ASSERT_TRUE(n > 0 && (size_t)n < sizeof(path));

    FILE *fp = fopen(path, "wb");
    TEST_ASSERT_NOT_NULL(fp);
    if (len > 0) {
        TEST_ASSERT_EQUAL_UINT(len, fwrite(data, 1, len, fp));
    }
    fclose(fp);
}

/**
 * @brief Écrit un fichier texte dans le répertoire donné
 * @param dir Répertoire cible
 * @param name Nom du fichier
 * @param text Chaîne à écrire
 */
static void write_file_text(const char *dir, const char *name, const char *text) {
    write_file_bytes(dir, name, text, strlen(text));
}

void setUp(void) {
    s_db = NULL;
    s_tmpDir[0] = '\0';
}

void tearDown(void) {
    db_close(s_db);
    s_db = NULL;
    if (s_tmpDir[0] != '\0') {
        remove_dir_recursive(s_tmpDir);
        s_tmpDir[0] = '\0';
    }
}

/**
 * @brief Vérifie db_strerror et db_map_sqlite_err sur tous les codes connus et inconnus
 */
void test_db_strerror_and_map_sqlite_err(void) {
    TEST_ASSERT_NOT_NULL(db_strerror(DB_OK));
    TEST_ASSERT_NOT_NULL(db_strerror(DB_ERR_INVALID_ARG));
    TEST_ASSERT_NOT_NULL(db_strerror(DB_ERR_ALLOC));
    TEST_ASSERT_NOT_NULL(db_strerror(DB_ERR_OPEN));
    TEST_ASSERT_NOT_NULL(db_strerror(DB_ERR_MIGRATION));
    TEST_ASSERT_NOT_NULL(db_strerror(DB_ERR_SCHEMA_OUTDATED));
    TEST_ASSERT_NOT_NULL(db_strerror(DB_ERR_QUERY));
    TEST_ASSERT_NOT_NULL(db_strerror(DB_ERR_NOT_FOUND));
    TEST_ASSERT_NOT_NULL(db_strerror(DB_ERR_CONFLICT));
    TEST_ASSERT_NOT_NULL(db_strerror(DB_ERR_BUSY));
    TEST_ASSERT_NOT_NULL(db_strerror(DB_ERR_IO));
    TEST_ASSERT_NOT_NULL(db_strerror((db_err_t)-999));

    TEST_ASSERT_EQUAL_INT(DB_OK, db_map_sqlite_err(TEST_SQLITE_OK));
    TEST_ASSERT_EQUAL_INT(DB_OK, db_map_sqlite_err(TEST_SQLITE_ROW));
    TEST_ASSERT_EQUAL_INT(DB_OK, db_map_sqlite_err(TEST_SQLITE_DONE));
    TEST_ASSERT_EQUAL_INT(DB_ERR_CONFLICT, db_map_sqlite_err(TEST_SQLITE_CONSTRAINT_UNIQUE));
    TEST_ASSERT_EQUAL_INT(DB_ERR_CONFLICT, db_map_sqlite_err(TEST_SQLITE_CONSTRAINT_PRIMARYKEY));
    TEST_ASSERT_EQUAL_INT(DB_ERR_CONFLICT, db_map_sqlite_err(TEST_SQLITE_CONSTRAINT_FOREIGNKEY));
    TEST_ASSERT_EQUAL_INT(DB_ERR_BUSY, db_map_sqlite_err(TEST_SQLITE_BUSY));
    TEST_ASSERT_EQUAL_INT(DB_ERR_BUSY, db_map_sqlite_err(TEST_SQLITE_LOCKED));
    TEST_ASSERT_EQUAL_INT(DB_ERR_ALLOC, db_map_sqlite_err(TEST_SQLITE_NOMEM));
    TEST_ASSERT_EQUAL_INT(DB_ERR_IO, db_map_sqlite_err(TEST_SQLITE_IOERR));
    TEST_ASSERT_EQUAL_INT(DB_ERR_IO, db_map_sqlite_err(TEST_SQLITE_IOERR_READ));
    TEST_ASSERT_EQUAL_INT(DB_ERR_QUERY, db_map_sqlite_err(TEST_SQLITE_ERROR));
}

/**
 * @brief Vérifie les gardes NULL, arguments vides et handles non initialisés
 */
void test_db_core_null_and_invalid_args(void) {
    int version = -1;
    db_t uninit = {0};

    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_open(NULL, &s_db));
    TEST_ASSERT_NULL(s_db);
    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_open("", &s_db));
    TEST_ASSERT_NULL(s_db);
    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_open(":memory:", NULL));

    db_close(NULL);

    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_get_version(NULL, &version));
    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_get_version(&uninit, &version));
    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_migrate(NULL, PI2ISERV_MIGRATIONS_DIR, true));
    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_migrate(&uninit, PI2ISERV_MIGRATIONS_DIR, true));

    TEST_ASSERT_FALSE(db_lock(NULL));
    TEST_ASSERT_FALSE(db_lock(&uninit));
    db_unlock(NULL);
    db_unlock(&uninit);

    TEST_ASSERT_EQUAL_INT(DB_OK, db_open(":memory:", &s_db));
    TEST_ASSERT_NOT_NULL(s_db);
    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_get_version(s_db, NULL));
    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_migrate(s_db, NULL, true));
    TEST_ASSERT_EQUAL_INT(DB_ERR_INVALID_ARG, db_migrate(s_db, "", true));

    TEST_ASSERT_TRUE(db_lock(s_db));
    db_unlock(s_db);
}

/**
 * @brief Vérifie db_migrate sur les vraies migrations SQL du projet et son idempotence
 */
void test_db_migrate_real_sql_and_idempotence(void) {
    int version = -1;

    TEST_ASSERT_EQUAL_INT(DB_OK, db_open(":memory:", &s_db));
    TEST_ASSERT_EQUAL_INT(DB_OK, db_get_version(s_db, &version));
    TEST_ASSERT_EQUAL_INT(0, version);

    TEST_ASSERT_EQUAL_INT(DB_ERR_SCHEMA_OUTDATED, db_migrate(s_db, PI2ISERV_MIGRATIONS_DIR, false));
    TEST_ASSERT_EQUAL_INT(DB_OK, db_get_version(s_db, &version));
    TEST_ASSERT_EQUAL_INT(0, version);

    TEST_ASSERT_EQUAL_INT(DB_OK, db_migrate(s_db, PI2ISERV_MIGRATIONS_DIR, true));
    TEST_ASSERT_EQUAL_INT(DB_OK, db_get_version(s_db, &version));
    TEST_ASSERT_EQUAL_INT(1, version);

    TEST_ASSERT_EQUAL_INT(DB_OK, db_migrate(s_db, PI2ISERV_MIGRATIONS_DIR, true));
    TEST_ASSERT_EQUAL_INT(DB_OK, db_migrate(s_db, PI2ISERV_MIGRATIONS_DIR, false));
    TEST_ASSERT_EQUAL_INT(DB_OK, db_get_version(s_db, &version));
    TEST_ASSERT_EQUAL_INT(1, version);
}

/**
 * @brief Vérifie le tri multi-fichiers et l'ignorance des fichiers non .sql
 */
void test_db_migrate_ordering_and_non_sql_ignored(void) {
    const char *dir = create_temp_dir();
    write_file_text(dir, "README.txt", "ignored file");
    write_file_text(dir, "002_add_child.sql",
                    "CREATE TABLE child (id INTEGER PRIMARY KEY, parent_id INTEGER NOT NULL REFERENCES parent(id));");
    write_file_text(dir, "001_add_parent.sql",
                    "CREATE TABLE parent (id INTEGER PRIMARY KEY);");

    TEST_ASSERT_EQUAL_INT(DB_OK, db_open(":memory:", &s_db));
    TEST_ASSERT_EQUAL_INT(DB_OK, db_migrate(s_db, dir, true));

    int version = -1;
    TEST_ASSERT_EQUAL_INT(DB_OK, db_get_version(s_db, &version));
    TEST_ASSERT_EQUAL_INT(2, version);
    TEST_ASSERT_EQUAL_INT(DB_OK, db_migrate(s_db, dir, false));
}

/**
 * @brief Vérifie le rejet des dossiers inexistants, noms invalides, doublons, fichiers vides ou binaires
 */
void test_db_migrate_validation_errors(void) {
    TEST_ASSERT_EQUAL_INT(DB_OK, db_open(":memory:", &s_db));
    TEST_ASSERT_EQUAL_INT(DB_ERR_IO, db_migrate(s_db, "/tmp/nonexistent_pimusiic_migrations_dir_xyz", true));

    const char *dir = create_temp_dir();
    write_file_text(dir, "bad.sql", "CREATE TABLE t (id INTEGER);");
    TEST_ASSERT_EQUAL_INT(DB_ERR_MIGRATION, db_migrate(s_db, dir, true));
    remove_dir_recursive(dir);

    dir = create_temp_dir();
    write_file_text(dir, "000_zero.sql", "CREATE TABLE t (id INTEGER);");
    TEST_ASSERT_EQUAL_INT(DB_ERR_MIGRATION, db_migrate(s_db, dir, true));
    remove_dir_recursive(dir);

    dir = create_temp_dir();
    write_file_text(dir, "001_.sql", "CREATE TABLE t (id INTEGER);");
    TEST_ASSERT_EQUAL_INT(DB_ERR_MIGRATION, db_migrate(s_db, dir, true));
    remove_dir_recursive(dir);

    dir = create_temp_dir();
    write_file_text(dir, "01_first.sql", "CREATE TABLE t1 (id INTEGER);");
    write_file_text(dir, "001_dup.sql", "CREATE TABLE t2 (id INTEGER);");
    TEST_ASSERT_EQUAL_INT(DB_ERR_MIGRATION, db_migrate(s_db, dir, true));
    remove_dir_recursive(dir);

    dir = create_temp_dir();
    write_file_bytes(dir, "001_empty.sql", "", 0);
    TEST_ASSERT_EQUAL_INT(DB_ERR_MIGRATION, db_migrate(s_db, dir, true));
    remove_dir_recursive(dir);

    dir = create_temp_dir();
    const char nulSql[] = "SELECT 1;\0SELECT 2;";
    write_file_bytes(dir, "001_nul.sql", nulSql, sizeof(nulSql) - 1);
    TEST_ASSERT_EQUAL_INT(DB_ERR_MIGRATION, db_migrate(s_db, dir, true));
    remove_dir_recursive(dir);

    dir = create_temp_dir();
    char subDir[512];
    snprintf(subDir, sizeof(subDir), "%s/001_subdir.sql", dir);
    TEST_ASSERT_EQUAL_INT(0, mkdir(subDir, 0700));
    TEST_ASSERT_EQUAL_INT(DB_ERR_MIGRATION, db_migrate(s_db, dir, true));
    remove_dir_recursive(dir);

    dir = create_temp_dir();
    write_file_text(dir, "001_v1.sql", "CREATE TABLE t1 (id INTEGER);");
    write_file_text(dir, "002_v2.sql", "CREATE TABLE t2 (id INTEGER);");
    TEST_ASSERT_EQUAL_INT(DB_OK, db_migrate(s_db, dir, true));
    char v2Path[512];
    snprintf(v2Path, sizeof(v2Path), "%s/002_v2.sql", dir);
    TEST_ASSERT_EQUAL_INT(0, unlink(v2Path));
    TEST_ASSERT_EQUAL_INT(DB_ERR_MIGRATION, db_migrate(s_db, dir, false));
}

/**
 * @brief Vérifie le rollback atomique si une migration échoue en cours d'exécution
 */
void test_db_migrate_atomic_rollback_on_broken_sql(void) {
    const char *dir = create_temp_dir();
    write_file_text(dir, "001_first.sql", "CREATE TABLE items (id INTEGER PRIMARY KEY);");
    write_file_text(dir, "002_broken.sql",
                    "CREATE TABLE rolled_back (id INTEGER PRIMARY KEY);\n"
                    "THIS IS INVALID SQL;");

    TEST_ASSERT_EQUAL_INT(DB_OK, db_open(":memory:", &s_db));
    TEST_ASSERT_EQUAL_INT(DB_ERR_MIGRATION, db_migrate(s_db, dir, true));

    int version = -1;
    TEST_ASSERT_EQUAL_INT(DB_OK, db_get_version(s_db, &version));
    TEST_ASSERT_EQUAL_INT(1, version);

    /* Sans IF NOT EXISTS : réussit uniquement si CREATE TABLE rolled_back a été annulé */
    char brokenPath[512];
    snprintf(brokenPath, sizeof(brokenPath), "%s/002_broken.sql", dir);
    TEST_ASSERT_EQUAL_INT(0, unlink(brokenPath));
    write_file_text(dir, "002_fixed.sql", "CREATE TABLE rolled_back (id INTEGER PRIMARY KEY);");

    TEST_ASSERT_EQUAL_INT(DB_OK, db_migrate(s_db, dir, true));
    TEST_ASSERT_EQUAL_INT(DB_OK, db_get_version(s_db, &version));
    TEST_ASSERT_EQUAL_INT(2, version);
}

/**
 * @brief Vérifie la persistance sur fichier disque en mode WAL après fermeture et réouverture
 */
void test_db_disk_persistence_wal_and_reopen(void) {
    const char *dir = create_temp_dir();
    char dbPath[512];
    snprintf(dbPath, sizeof(dbPath), "%s/persist.db", dir);

    TEST_ASSERT_EQUAL_INT(DB_OK, db_open(dbPath, &s_db));
    TEST_ASSERT_EQUAL_INT(DB_OK, db_migrate(s_db, PI2ISERV_MIGRATIONS_DIR, true));

    int64_t createdId = 0;
    TEST_ASSERT_EQUAL_INT(DB_OK, db_user_create(s_db, "alice", "$argon2id$persisted", &createdId));
    TEST_ASSERT_GREATER_THAN_INT64(0, createdId);

    db_close(s_db);
    s_db = NULL;

    TEST_ASSERT_EQUAL_INT(DB_OK, db_open(dbPath, &s_db));
    int version = -1;
    TEST_ASSERT_EQUAL_INT(DB_OK, db_get_version(s_db, &version));
    TEST_ASSERT_EQUAL_INT(1, version);
    TEST_ASSERT_EQUAL_INT(DB_OK, db_migrate(s_db, PI2ISERV_MIGRATIONS_DIR, false));

    db_user_t user;
    TEST_ASSERT_EQUAL_INT(DB_OK, db_user_find_by_username(s_db, "alice", &user));
    TEST_ASSERT_EQUAL_INT64(createdId, user.id);
    TEST_ASSERT_EQUAL_STRING("alice", user.username);
    TEST_ASSERT_EQUAL_STRING("$argon2id$persisted", user.password);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_db_strerror_and_map_sqlite_err);
    RUN_TEST(test_db_core_null_and_invalid_args);
    RUN_TEST(test_db_migrate_real_sql_and_idempotence);
    RUN_TEST(test_db_migrate_ordering_and_non_sql_ignored);
    RUN_TEST(test_db_migrate_validation_errors);
    RUN_TEST(test_db_migrate_atomic_rollback_on_broken_sql);
    RUN_TEST(test_db_disk_persistence_wal_and_reopen);

    return UNITY_END();
}
