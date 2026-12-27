/**
 * @file db_core.h
 * @brief Connexion thread-safe a une db
 */
#ifndef PI2ISERV_DB_CORE_H
#define PI2ISERV_DB_CORE_H

#include <semaphore.h>
#include <stdbool.h>

#define DB_BUSY_TIMEOUT_MS 5000

struct sqlite3;

/**
 * @brief Codes d'erreur de la couche bdd
 */
typedef enum {
    DB_OK = 0, /**< Succès */
    DB_ERR_INVALID_ARG = -1, /**< Paramètre invalide */
    DB_ERR_ALLOC = -2, /**< Échec d'allocation mémoire */
    DB_ERR_OPEN = -3, /**< Échec d'ouverture ou de configuration SQLite */
    DB_ERR_MIGRATION = -4, /**< Échec d'application d'une migration */
    DB_ERR_SCHEMA_OUTDATED = -5, /**< Schéma en retard par rapport aux migrations disponibles */
    DB_ERR_QUERY = -6, /**< Échec d'exécution d'une requête SQL */
    DB_ERR_NOT_FOUND = -7, /**< Enregistrement introuvable */
    DB_ERR_CONFLICT = -8, /**< Violation de contrainte d'unicité */
    DB_ERR_BUSY = -9, /**< Base verrouillée ou occupée */
    DB_ERR_IO = -10 /**< Erreur d'entrée/sortie fichier ou disque */
} db_err_t;

/**
 * @brief Handle de connexion SQLite thread safe
 */
typedef struct {
    struct sqlite3 *conn; /**< curseur SQLite */
    sem_t lockSem; /**< mutex */
    bool lockInitialized; /**< indique si la mutex a été initialisé */
} db_t;

/**
 * @brief Convertit un code d'erreur DB en string
 * @param err Code d'erreur DB
 * @return Message d'erreur
 */
const char *db_strerror(db_err_t err);

/**
 * @brief Ouvre db SQLite
 * @param path Chemin du fichier SQLite
 * @param outDb Pointeur de sortie recevant le handle alloué (à libérer via db_close())
 * @return DB_OK en cas de succès, ou un code d'erreur négatif
 */
db_err_t db_open(const char *path, db_t **outDb);

/**
 * @brief Ferme la connexion SQLite et libère les ressources
 * @param db Handle de base de données à fermer
 */
void db_close(db_t *db);

/**
 * @brief Lit la version courante du schéma
 * @param db Handle de base de données ouvert
 * @param outVersion Version de schéma lue
 * @return DB_OK en cas de succès, ou un code d'erreur négatif
 */
db_err_t db_get_version(db_t *db, int *outVersion);

/**
 * @brief Vérifie ou applique les migrations SQL d'un répertoire
 * @param db Handle de base de données ouvert
 * @param migrationsDir Répertoire contenant les fichiers `<N>_<nom>.sql`
 * @param apply Applique les migrations si true, vérifie seulement si false
 * @return DB_OK si à jour/migré, DB_ERR_SCHEMA_OUTDATED si en retard et !apply, ou autre erreur
 */
db_err_t db_migrate(db_t *db, const char *migrationsDir, bool apply);

/**
 * @brief Prend la mutex sur la connexion DB
 * @param db Handle de base de données
 * @return true si le verrou est acquis, false sinon
 */
bool db_lock(db_t *db);

/**
 * @brief Libère la mutex sur la connexion DB
 * @param db Handle de base de données
 */
void db_unlock(db_t *db);

/**
 * @brief Traduit un code retour SQLite en db_err_t
 * @param sqliteRc Code retour SQLite
 * @return Code d'erreur db_err_t correspondant
 */
db_err_t db_map_sqlite_err(int sqliteRc);

#endif /* PI2ISERV_DB_CORE_H */
