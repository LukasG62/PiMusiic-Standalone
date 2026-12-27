#include "pi2iserv/db/db_user.h"

#include <sqlite3.h>
#include <stddef.h>
#include <string.h>

db_err_t db_user_create(db_t *db, const char *username, const char *password, int64_t *outUserId) {
    if (!db || !db->conn || !username || !password) return DB_ERR_INVALID_ARG;

    size_t userLen = strlen(username);
    size_t passLen = strlen(password);
    if (userLen == 0 || userLen > DB_USER_USERNAME_MAX) return DB_ERR_INVALID_ARG;
    if (passLen == 0 || passLen > DB_USER_PASSWORD_MAX) return DB_ERR_INVALID_ARG;
    if (!db_lock(db)) return DB_ERR_INVALID_ARG;

    static const char *const sql = "INSERT INTO users (username, password) VALUES (?1, ?2);";

    sqlite3_stmt *stmt = NULL;
    db_err_t err = DB_ERR_QUERY;
    int rc = sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        err = db_map_sqlite_err(rc);
        goto cleanup;
    }

    rc = sqlite3_bind_text(stmt, 1, username, (int)userLen, SQLITE_STATIC);
    if (rc != SQLITE_OK) {
        err = db_map_sqlite_err(rc);
        goto cleanup;
    }

    rc = sqlite3_bind_text(stmt, 2, password, (int)passLen, SQLITE_STATIC);
    if (rc != SQLITE_OK) {
        err = db_map_sqlite_err(rc);
        goto cleanup;
    }

    rc = sqlite3_step(stmt);
    if (rc == SQLITE_DONE) {
        if (outUserId) *outUserId = (int64_t)sqlite3_last_insert_rowid(db->conn);
        err = DB_OK;
    } else if (rc != SQLITE_ROW) {
        err = db_map_sqlite_err(rc);
    }

cleanup:
    sqlite3_finalize(stmt);
    db_unlock(db);
    return err;
}

db_err_t db_user_find_by_username(db_t *db, const char *username, db_user_t *outUser) {
    if (outUser) memset(outUser, 0, sizeof(*outUser));
    if (!db || !db->conn || !username || !outUser) return DB_ERR_INVALID_ARG;

    size_t userLen = strlen(username);
    if (userLen == 0 || userLen > DB_USER_USERNAME_MAX) return DB_ERR_INVALID_ARG;
    if (!db_lock(db)) return DB_ERR_INVALID_ARG;

    static const char *const sql = "SELECT id, username, password, created_at FROM users WHERE username = ?1;";

    sqlite3_stmt *stmt = NULL;
    db_err_t err = DB_ERR_QUERY;
    int rc = sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        err = db_map_sqlite_err(rc);
        goto cleanup;
    }

    rc = sqlite3_bind_text(stmt, 1, username, (int)userLen, SQLITE_STATIC);
    if (rc != SQLITE_OK) {
        err = db_map_sqlite_err(rc);
        goto cleanup;
    }

    rc = sqlite3_step(stmt);
    if (rc == SQLITE_DONE) {
        err = DB_ERR_NOT_FOUND;
        goto cleanup;
    }
    if (rc != SQLITE_ROW) {
        err = db_map_sqlite_err(rc);
        goto cleanup;
    }

    const unsigned char *colUser = sqlite3_column_text(stmt, 1);
    int colUserBytes = sqlite3_column_bytes(stmt, 1);
    const unsigned char *colPass = sqlite3_column_text(stmt, 2);
    int colPassBytes = sqlite3_column_bytes(stmt, 2);
    const unsigned char *colCreatedAt = sqlite3_column_text(stmt, 3);
    int colCreatedAtBytes = sqlite3_column_bytes(stmt, 3);

    if (!colUser || !colPass || !colCreatedAt ||
        colUserBytes < 0 || colPassBytes < 0 || colCreatedAtBytes < 0 ||
        (size_t)colUserBytes > DB_USER_USERNAME_MAX ||
        (size_t)colPassBytes > DB_USER_PASSWORD_MAX ||
        (size_t)colCreatedAtBytes > DB_USER_DATETIME_MAX) {
        err = DB_ERR_QUERY;
        goto cleanup;
    }

    outUser->id = (int64_t)sqlite3_column_int64(stmt, 0);
    memcpy(outUser->username, colUser, (size_t)colUserBytes);
    outUser->username[colUserBytes] = '\0';
    memcpy(outUser->password, colPass, (size_t)colPassBytes);
    outUser->password[colPassBytes] = '\0';
    memcpy(outUser->createdAt, colCreatedAt, (size_t)colCreatedAtBytes);
    outUser->createdAt[colCreatedAtBytes] = '\0';
    err = DB_OK;

cleanup:
    sqlite3_finalize(stmt);
    db_unlock(db);
    return err;
}
