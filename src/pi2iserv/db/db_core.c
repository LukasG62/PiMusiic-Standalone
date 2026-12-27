#include "pi2iserv/db/db_core.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define DB_MAX_MIGRATION_FILE_SIZE (1024U * 1024U)

/**
 * @brief Structure représentant un fichier de migration SQL
 */
typedef struct {
    int version;
    char *path;
} db_migration_file_t;

/**
 * @brief Exécute une instruction SQL simple sans callback
 * @param conn Connexion SQLite active
 * @param sql Requête SQL
 * @return true si SQLITE_OK, false sinon
 */
static bool exec_sql_simple(struct sqlite3 *conn, const char *sql) {
    return sqlite3_exec(conn, sql, NULL, NULL, NULL) == SQLITE_OK;
}

/**
 * @brief Lit user_version sur une connexion déjà verrouillée
 * @param conn Connexion SQLite active
 * @param outVersion Version lue
 * @return DB_OK ou code d'erreur DB
 */
static db_err_t get_version_locked(struct sqlite3 *conn, int *outVersion) {
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(conn, "PRAGMA user_version;", -1, &stmt, NULL);
    if (rc != SQLITE_OK) return db_map_sqlite_err(rc);

    db_err_t err = DB_ERR_QUERY;
    rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) {
        *outVersion = sqlite3_column_int(stmt, 0);
        err = DB_OK;
    } else if (rc != SQLITE_DONE) {
        err = db_map_sqlite_err(rc);
    }

    sqlite3_finalize(stmt);
    return err;
}

/**
 * @brief Vérifie si un nom de fichier se termine par ".sql"
 * @param name Nom d'entrée
 * @return true si suffixe ".sql", false sinon
 */
static bool has_sql_suffix(const char *name) {
    size_t len = strlen(name);
    return len >= 4U && strcmp(name + len - 4U, ".sql") == 0;
}

/**
 * @brief Extrait le numéro de version d'un nom <chiffres>_<nom>.sql
 * @param filename Nom du fichier SQL
 * @param outVersion Version extraite
 * @return true si le format et la version sont valides, false sinon
 */
static bool parse_migration_version(const char *filename, int *outVersion) {
    size_t len = strlen(filename);
    if (len < 7U) return false;
    size_t baseLen = len - 4U;

    size_t i = 0;
    while (i < baseLen && isdigit((unsigned char)filename[i])) i++;
    if (i == 0 || i + 1U >= baseLen || filename[i] != '_') return false;

    errno = 0;
    char *endptr = NULL;
    long val = strtol(filename, &endptr, 10);
    if (errno != 0 || endptr != filename + i || val <= 0 || val > INT_MAX) return false;

    *outVersion = (int)val;
    return true;
}

/**
 * @brief Compare deux migrations par numéro de version croissant pour qsort
 * @param a Première migration
 * @param b Seconde migration
 * @return -1, 0 ou 1
 */
static int compare_migrations(const void *a, const void *b) {
    const db_migration_file_t *ma = (const db_migration_file_t *)a;
    const db_migration_file_t *mb = (const db_migration_file_t *)b;
    if (ma->version < mb->version) return -1;
    if (ma->version > mb->version) return 1;
    return 0;
}

/**
 * @brief Libère un tableau de migrations et ses chemins
 * @param list Tableau de migrations
 * @param count Nombre d'éléments
 */
static void free_migration_list(db_migration_file_t *list, size_t count) {
    if (!list) return;
    for (size_t i = 0; i < count; i++) {
        free(list[i].path);
    }
    free(list);
}

/**
 * @brief Construit le chemin complet <dir>/<name> sans troncature
 * @param dir Répertoire parent
 * @param name Nom du fichier
 * @return Chaîne allouée ou NULL si échec d'allocation
 */
static char *join_path(const char *dir, const char *name) {
    size_t dirLen = strlen(dir);
    size_t nameLen = strlen(name);
    bool hasSlash = (dirLen > 0 && dir[dirLen - 1] == '/');
    size_t totalLen = dirLen + (hasSlash ? 0U : 1U) + nameLen + 1U;

    char *full = malloc(totalLen);
    if (!full) return NULL;

    memcpy(full, dir, dirLen);
    size_t pos = dirLen;
    if (!hasSlash) full[pos++] = '/';
    memcpy(full + pos, name, nameLen);
    full[pos + nameLen] = '\0';
    return full;
}

/**
 * @brief Lit un fichier SQL entier en mémoire
 * @param path Chemin du fichier SQL
 * @param outSql Buffer alloué terminé
 * @return DB_OK ou code d'erreur DB
 */
static db_err_t read_sql_file(const char *path, char **outSql) {
    *outSql = NULL;

    FILE *fp = fopen(path, "rb");
    if (!fp) return DB_ERR_IO;

    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return DB_ERR_IO;
    }

    long fileSize = ftell(fp);
    if (fileSize < 0) {
        fclose(fp);
        return DB_ERR_IO;
    }
    if (fileSize == 0 || (size_t)fileSize > DB_MAX_MIGRATION_FILE_SIZE) {
        fclose(fp);
        return DB_ERR_MIGRATION;
    }

    if (fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return DB_ERR_IO;
    }

    char *buf = malloc((size_t)fileSize + 1U);
    if (!buf) {
        fclose(fp);
        return DB_ERR_ALLOC;
    }

    size_t nread = fread(buf, 1, (size_t)fileSize, fp);
    fclose(fp);
    if (nread != (size_t)fileSize) {
        free(buf);
        return DB_ERR_IO;
    }
    if (memchr(buf, '\0', nread) != NULL) {
        free(buf);
        return DB_ERR_MIGRATION;
    }

    buf[nread] = '\0';
    *outSql = buf;
    return DB_OK;
}

/**
 * @brief Scanne, valide et trie les fichiers de migration d'un répertoire
 * @param migrationsDir Répertoire à scanner
 * @param outList Tableau trié alloué en sortie
 * @param outCount Nombre de migrations trouvées
 * @return DB_OK ou code d'erreur DB
 */
static db_err_t scan_migrations(const char *migrationsDir, db_migration_file_t **outList, size_t *outCount) {
    *outList = NULL;
    *outCount = 0;

    DIR *dir = opendir(migrationsDir);
    if (!dir) return DB_ERR_IO;

    db_migration_file_t *list = NULL;
    size_t count = 0;
    size_t capacity = 0;
    db_err_t err = DB_OK;

    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            if (errno != 0) {
                err = DB_ERR_IO;
                goto error;
            }
            break;
        }

        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        if (!has_sql_suffix(entry->d_name)) continue;

        int version = 0;
        if (!parse_migration_version(entry->d_name, &version)) {
            err = DB_ERR_MIGRATION;
            goto error;
        }

        char *fullPath = join_path(migrationsDir, entry->d_name);
        if (!fullPath) {
            err = DB_ERR_ALLOC;
            goto error;
        }

        struct stat st;
        if (stat(fullPath, &st) != 0) {
            free(fullPath);
            err = DB_ERR_IO;
            goto error;
        }
        if (!S_ISREG(st.st_mode)) {
            free(fullPath);
            err = DB_ERR_MIGRATION;
            goto error;
        }

        if (count == capacity) {
            size_t newCap = capacity == 0 ? 8U : capacity * 2U;
            db_migration_file_t *grown = realloc(list, newCap * sizeof(*list));
            if (!grown) {
                free(fullPath);
                err = DB_ERR_ALLOC;
                goto error;
            }
            list = grown;
            capacity = newCap;
        }

        list[count].version = version;
        list[count].path = fullPath;
        count++;
    }

    closedir(dir);
    dir = NULL;

    if (count > 1U) {
        qsort(list, count, sizeof(*list), compare_migrations);
        for (size_t i = 1; i < count; i++) {
            if (list[i].version == list[i - 1].version) {
                err = DB_ERR_MIGRATION;
                goto error;
            }
        }
    }

    *outList = list;
    *outCount = count;
    return DB_OK;

error:
    if (dir) closedir(dir);
    free_migration_list(list, count);
    return err;
}

/**
 * @brief Annule la transaction active sur erreur si l'autocommit est désactivé
 * @param conn Connexion SQLite active
 */
static void rollback_if_active(struct sqlite3 *conn) {
    if (!sqlite3_get_autocommit(conn)) {
        exec_sql_simple(conn, "ROLLBACK;");
    }
}

const char *db_strerror(db_err_t err) {
    switch (err) {
        case DB_OK: return "Success";
        case DB_ERR_INVALID_ARG: return "Invalid argument";
        case DB_ERR_ALLOC: return "Out of memory";
        case DB_ERR_OPEN: return "Failed to open database";
        case DB_ERR_MIGRATION: return "Database migration failed";
        case DB_ERR_SCHEMA_OUTDATED: return "Database schema is outdated";
        case DB_ERR_QUERY: return "Database query failed";
        case DB_ERR_NOT_FOUND: return "Record not found";
        case DB_ERR_CONFLICT: return "Record conflict";
        case DB_ERR_BUSY: return "Database is busy";
        case DB_ERR_IO: return "Database I/O error";
        default: return "Unknown database error";
    }
}

db_err_t db_open(const char *path, db_t **outDb) {
    if (outDb) *outDb = NULL;
    if (!path || path[0] == '\0' || !outDb) return DB_ERR_INVALID_ARG;

    db_t *db = calloc(1, sizeof(db_t));
    if (!db) return DB_ERR_ALLOC;

    if (sem_init(&db->lockSem, 0, 1) != 0) {
        free(db);
        return DB_ERR_OPEN;
    }
    db->lockInitialized = true;

    int rc = sqlite3_open_v2(path, &db->conn, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, NULL);
    if (rc != SQLITE_OK) {
        db_close(db);
        return DB_ERR_OPEN;
    }

    sqlite3_extended_result_codes(db->conn, 1);
    sqlite3_busy_timeout(db->conn, DB_BUSY_TIMEOUT_MS);

    if (!exec_sql_simple(db->conn, "PRAGMA foreign_keys = ON;") ||
        !exec_sql_simple(db->conn, "PRAGMA journal_mode = WAL;") ||
        !exec_sql_simple(db->conn, "PRAGMA synchronous = NORMAL;")) {
        db_close(db);
        return DB_ERR_OPEN;
    }

    *outDb = db;
    return DB_OK;
}

void db_close(db_t *db) {
    if (!db) return;

    if (db->conn) {
        sqlite3_close(db->conn);
        db->conn = NULL;
    }
    if (db->lockInitialized) {
        sem_destroy(&db->lockSem);
        db->lockInitialized = false;
    }
    free(db);
}

db_err_t db_get_version(db_t *db, int *outVersion) {
    if (!db || !db->conn || !outVersion) return DB_ERR_INVALID_ARG;
    if (!db_lock(db)) return DB_ERR_INVALID_ARG;

    db_err_t err = get_version_locked(db->conn, outVersion);
    db_unlock(db);
    return err;
}

db_err_t db_migrate(db_t *db, const char *migrationsDir, bool apply) {
    if (!db || !db->conn || !migrationsDir || migrationsDir[0] == '\0') return DB_ERR_INVALID_ARG;

    db_migration_file_t *migrations = NULL;
    size_t count = 0;
    db_err_t err = scan_migrations(migrationsDir, &migrations, &count);
    if (err != DB_OK) return err;

    if (!db_lock(db)) {
        free_migration_list(migrations, count);
        return DB_ERR_INVALID_ARG;
    }

    int currentVersion = 0;
    err = get_version_locked(db->conn, &currentVersion);
    if (err != DB_OK) goto cleanup;

    if (count > 0 && currentVersion > migrations[count - 1].version) {
        err = DB_ERR_MIGRATION;
        goto cleanup;
    }

    size_t firstPending = count;
    for (size_t i = 0; i < count; i++) {
        if (migrations[i].version > currentVersion) {
            firstPending = i;
            break;
        }
    }

    if (firstPending == count) {
        err = DB_OK;
        goto cleanup;
    }

    if (!apply) {
        err = DB_ERR_SCHEMA_OUTDATED;
        goto cleanup;
    }

    for (size_t i = firstPending; i < count; i++) {
        char *sql = NULL;
        err = read_sql_file(migrations[i].path, &sql);
        if (err != DB_OK) goto cleanup;

        if (!exec_sql_simple(db->conn, "BEGIN IMMEDIATE;")) {
            free(sql);
            err = DB_ERR_MIGRATION;
            goto cleanup;
        }

        int rc = sqlite3_exec(db->conn, sql, NULL, NULL, NULL);
        free(sql);
        if (rc != SQLITE_OK) {
            rollback_if_active(db->conn);
            err = DB_ERR_MIGRATION;
            goto cleanup;
        }

        char pragmaSql[64];
        snprintf(pragmaSql, sizeof(pragmaSql), "PRAGMA user_version = %d;", migrations[i].version);
        if (!exec_sql_simple(db->conn, pragmaSql)) {
            rollback_if_active(db->conn);
            err = DB_ERR_MIGRATION;
            goto cleanup;
        }

        if (!exec_sql_simple(db->conn, "COMMIT;")) {
            rollback_if_active(db->conn);
            err = DB_ERR_MIGRATION;
            goto cleanup;
        }
    }

    err = DB_OK;

cleanup:
    db_unlock(db);
    free_migration_list(migrations, count);
    return err;
}

bool db_lock(db_t *db) {
    if (!db || !db->lockInitialized) return false;

    int rc;
    do {
        rc = sem_wait(&db->lockSem);
    } while (rc == -1 && errno == EINTR);

    return rc == 0;
}

void db_unlock(db_t *db) {
    if (!db || !db->lockInitialized) return;
    sem_post(&db->lockSem);
}

db_err_t db_map_sqlite_err(int sqliteRc) {
    switch (sqliteRc) {
        case SQLITE_OK:
        case SQLITE_DONE:
        case SQLITE_ROW: return DB_OK;
        case SQLITE_CONSTRAINT_UNIQUE:
        case SQLITE_CONSTRAINT_PRIMARYKEY:
        case SQLITE_CONSTRAINT_FOREIGNKEY: return DB_ERR_CONFLICT;
        case SQLITE_BUSY:
        case SQLITE_LOCKED: return DB_ERR_BUSY;
        case SQLITE_NOMEM: return DB_ERR_ALLOC;
        case SQLITE_IOERR: return DB_ERR_IO;
        default: break;
    }

    int primaryRc = sqliteRc & 0xFF;
    if (primaryRc == SQLITE_IOERR) return DB_ERR_IO;
    if (primaryRc == SQLITE_BUSY || primaryRc == SQLITE_LOCKED) return DB_ERR_BUSY;
    return DB_ERR_QUERY;
}
