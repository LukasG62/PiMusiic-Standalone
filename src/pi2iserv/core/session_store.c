#include "pi2iserv/core/session_store.h"

#include <errno.h>
#include <semaphore.h>
#include <sodium.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SESSION_STORE_INITIAL_CAPACITY 64U
#define SESSION_STORE_MAX_COLLISION_RETRIES 8U

_Static_assert(MPP_TOKEN_SIZE >= 8, "MPP_TOKEN_SIZE must be at least 8 bytes");

/**
 * @brief Entrée de session dans la table de hachage
 */
typedef struct __session_entry_t {
    uint8_t token[MPP_TOKEN_SIZE]; //!< Token de session et clé de hachage
    int64_t userId; //!< Identifiant utilisateur associé
    uint64_t expiresAtMs; //!< Horodatage d'expiration en millisecondes
    uint64_t lastTouchSeq; //!< Séquence de la dernière utilisation
    struct __session_entry_t *next;
} session_entry_t;

struct __session_store_t {
    session_entry_t **buckets;
    size_t capacity;
    size_t count;
    uint32_t ttlSeconds;
    size_t maxSessionsPerUser;
    uint64_t seqCounter;
    session_store_clock_fn clockFn;
    void *clockCtx;
    sem_t lockSem;
    bool lockInitialized;
};

/**
 * @brief Retourne l'horloge monotone POSIX en millisecondes
 * @param userData Contexte inutilisé
 * @return Horodatage monotone en millisecondes
 */
static uint64_t default_clock_ms(void *userData) {
    (void)userData;
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
}

/**
 * @brief Lit l'instant courant du store via son horloge configurée
 * @param store Store de sessions
 * @return Horodatage courant en millisecondes
 */
static uint64_t get_now_ms(const session_store_t *store) {
    return store->clockFn ? store->clockFn(store->clockCtx) : default_clock_ms(NULL);
}

/**
 * @brief Calcule l'horodatage d'expiration
 * @param nowMs Instant courant en millisecondes
 * @param ttlSeconds Durée TTL en secondes
 * @return Horodatage d'expiration en millisecondes
 */
static uint64_t compute_expires_at(uint64_t nowMs, uint32_t ttlSeconds) {
    uint64_t ttlMs = (uint64_t)ttlSeconds * 1000ULL;
    if (UINT64_MAX - nowMs < ttlMs) return UINT64_MAX;
    return nowMs + ttlMs;
}

/**
 * @brief Acquiert le verrou du store en gérant EINTR
 * @param store Store de sessions
 */
static void store_lock(session_store_t *store) {
    int ret;
    do {
        ret = sem_wait(&store->lockSem);
    } while (ret < 0 && errno == EINTR);
}

/**
 * @brief Relâche le verrou du store
 * @param store Store de sessions
 */
static void store_unlock(session_store_t *store) {
    sem_post(&store->lockSem);
}

/**
 * @brief Calcule l'indice de bucket à partir des 8 premiers octets du token
 * @param token Token de session
 * @param capacity Capacité courante de la table (puissance de 2)
 * @return Indice de bucket dans [0, capacity - 1]
 */
static size_t token_bucket_index(const uint8_t token[MPP_TOKEN_SIZE], size_t capacity) {
    uint64_t h = ((uint64_t)token[0] << 56) | ((uint64_t)token[1] << 48) |
                 ((uint64_t)token[2] << 40) | ((uint64_t)token[3] << 32) |
                 ((uint64_t)token[4] << 24) | ((uint64_t)token[5] << 16) |
                 ((uint64_t)token[6] << 8)  | (uint64_t)token[7];
    return (size_t)(h & (uint64_t)(capacity - 1U));
}

/**
 * @brief libère une entrée de session et efface le token de façon sécurisée
 * @param entry Entrée à libérer
 */
static void free_entry(session_entry_t *entry) {
    if (!entry) return;
    sodium_memzero(entry, sizeof(*entry));
    free(entry);
}

/**
 * @brief Recherche un token dans la table
 * @param store Store
 * @param token Token
 * @param outBucketIdx Indice du bucket trouvé
 * @param outPrev Entrée précédente dans la chaîne
 * @return Pointeur vers l'entrée trouvée ou NULL
 */
static session_entry_t *find_entry(session_store_t *store, const uint8_t token[MPP_TOKEN_SIZE], size_t *outBucketIdx, session_entry_t **outPrev) {
    size_t idx = token_bucket_index(token, store->capacity);
    session_entry_t *prev = NULL;
    session_entry_t *curr = store->buckets[idx];

    while (curr) {
        if (sodium_memcmp(curr->token, token, MPP_TOKEN_SIZE) == 0) {
            if (outBucketIdx) *outBucketIdx = idx;
            if (outPrev) *outPrev = prev;
            return curr;
        }
        prev = curr;
        curr = curr->next;
    }
    return NULL;
}

/**
 * @brief Supprime toutes les entrées expirées de la table
 * @param store Store
 * @param nowMs Instant courant en millisecondes
 */
static void purge_expired(session_store_t *store, uint64_t nowMs) {
    for (size_t i = 0; i < store->capacity; i++) {
        session_entry_t **link = &store->buckets[i];
        while (*link) {
            session_entry_t *entry = *link;
            if (nowMs >= entry->expiresAtMs) {
                *link = entry->next;
                store->count--;
                free_entry(entry);
            } else {
                link = &entry->next;
            }
        }
    }
}

/**
 * @brief Redimensionne et réindexe la table de hachage
 * @param store Store
 * @param newCapacity Nouvelle capacité (puissance de 2)
 * @return true si le redimensionnement réussit, false en cas d'échec d'allocation
 */
static bool rehash(session_store_t *store, size_t newCapacity) {
    session_entry_t **newBuckets = calloc(newCapacity, sizeof(session_entry_t *));
    if (!newBuckets) return false;

    for (size_t i = 0; i < store->capacity; i++) {
        session_entry_t *entry = store->buckets[i];
        while (entry) {
            session_entry_t *next = entry->next;
            size_t idx = token_bucket_index(entry->token, newCapacity);
            entry->next = newBuckets[idx];
            newBuckets[idx] = entry;
            entry = next;
        }
    }

    free(store->buckets);
    store->buckets = newBuckets;
    store->capacity = newCapacity;
    return true;
}

/**
 * @brief Évince les sessions actives les plus inactives d'un utilisateur pour respecter le plafond
 * @param store Store
 * @param userId Identifiant utilisateur
 * @param nowMs Instant courant en millisecondes
 */
static void evict_excess_user_sessions(session_store_t *store, int64_t userId, uint64_t nowMs) {
    size_t activeCount = 0;
    for (size_t i = 0; i < store->capacity; i++) {
        for (session_entry_t *entry = store->buckets[i]; entry; entry = entry->next) {
            if (entry->userId == userId && nowMs < entry->expiresAtMs) activeCount++;
        }
    }

    while (activeCount >= store->maxSessionsPerUser) {
        session_entry_t **victimLink = NULL;
        session_entry_t *victim = NULL;

        for (size_t i = 0; i < store->capacity; i++) {
            session_entry_t **link = &store->buckets[i];
            while (*link) {
                session_entry_t *entry = *link;
                if (entry->userId == userId && nowMs < entry->expiresAtMs) {
                    bool isOlder = !victim || entry->expiresAtMs < victim->expiresAtMs || (entry->expiresAtMs == victim->expiresAtMs && entry->lastTouchSeq < victim->lastTouchSeq);
                    if (isOlder) {
                        victim = entry;
                        victimLink = link;
                    }
                }
                link = &entry->next;
            }
        }

        if (!victim) break;
        *victimLink = victim->next;
        store->count--;
        free_entry(victim);
        activeCount--;
    }
}

const char *session_store_strerror(session_store_err_t err) {
    switch (err) {
        case SESSION_STORE_OK: return "Success";
        case SESSION_STORE_ERR_INVALID_ARG: return "Invalid argument";
        case SESSION_STORE_ERR_ALLOC: return "Memory allocation failed";
        case SESSION_STORE_ERR_INTERNAL: return "Internal session store error";
        case SESSION_STORE_ERR_NOT_FOUND: return "Session not found";
        case SESSION_STORE_ERR_EXPIRED: return "Session expired";
        default: return "Unknown session store error";
    }
}

session_store_err_t session_store_create(uint32_t ttlSeconds, size_t maxSessionsPerUser, session_store_t **outStore) {
    if (outStore) *outStore = NULL;
    if (ttlSeconds == 0 || maxSessionsPerUser == 0 || !outStore) return SESSION_STORE_ERR_INVALID_ARG;
    if (sodium_init() < 0) return SESSION_STORE_ERR_INTERNAL;

    session_store_t *store = calloc(1, sizeof(session_store_t));
    if (!store) return SESSION_STORE_ERR_ALLOC;

    store->buckets = calloc(SESSION_STORE_INITIAL_CAPACITY, sizeof(session_entry_t *));
    if (!store->buckets) {
        session_store_destroy(store);
        return SESSION_STORE_ERR_ALLOC;
    }

    store->capacity = SESSION_STORE_INITIAL_CAPACITY;
    store->ttlSeconds = ttlSeconds;
    store->maxSessionsPerUser = maxSessionsPerUser;

    if (sem_init(&store->lockSem, 0, 1) != 0) {
        session_store_destroy(store);
        return SESSION_STORE_ERR_INTERNAL;
    }
    store->lockInitialized = true;

    *outStore = store;
    return SESSION_STORE_OK;
}

void session_store_destroy(session_store_t *store) {
    if (!store) return;

    if (store->buckets) {
        for (size_t i = 0; i < store->capacity; i++) {
            session_entry_t *entry = store->buckets[i];
            while (entry) {
                session_entry_t *next = entry->next;
                free_entry(entry);
                entry = next;
            }
        }
        free(store->buckets);
    }

    if (store->lockInitialized) sem_destroy(&store->lockSem);
    sodium_memzero(store, sizeof(*store));
    free(store);
}

void session_store_set_clock(session_store_t *store, session_store_clock_fn clockFn, void *clockCtx) {
    if (!store) return;
    store_lock(store);
    store->clockFn = clockFn;
    store->clockCtx = clockFn ? clockCtx : NULL;
    store_unlock(store);
}

session_store_err_t session_store_issue(session_store_t *store, int64_t userId, uint8_t outToken[MPP_TOKEN_SIZE], uint32_t *outTtlSeconds) {
    if (!store || userId <= 0 || !outToken) return SESSION_STORE_ERR_INVALID_ARG;

    session_entry_t *newEntry = calloc(1, sizeof(session_entry_t));
    if (!newEntry) return SESSION_STORE_ERR_ALLOC;

    store_lock(store);

    uint64_t nowMs = get_now_ms(store);
    if (store->count + 1U >= (store->capacity / 4U) * 3U) {
        purge_expired(store, nowMs);
        if (store->count + 1U >= (store->capacity / 4U) * 3U && store->capacity <= SIZE_MAX / 2U) {
            (void)rehash(store, store->capacity * 2U);
        }
    }

    bool unique = false;
    for (unsigned int attempt = 0; attempt < SESSION_STORE_MAX_COLLISION_RETRIES; attempt++) {
        randombytes_buf(newEntry->token, MPP_TOKEN_SIZE);
        if (!find_entry(store, newEntry->token, NULL, NULL)) {
            unique = true;
            break;
        }
    }

    if (!unique) {
        store_unlock(store);
        free_entry(newEntry);
        return SESSION_STORE_ERR_INTERNAL;
    }

    evict_excess_user_sessions(store, userId, nowMs);

    newEntry->userId = userId;
    newEntry->expiresAtMs = compute_expires_at(nowMs, store->ttlSeconds);
    newEntry->lastTouchSeq = ++store->seqCounter;

    size_t idx = token_bucket_index(newEntry->token, store->capacity);
    newEntry->next = store->buckets[idx];
    store->buckets[idx] = newEntry;
    store->count++;

    memcpy(outToken, newEntry->token, MPP_TOKEN_SIZE);
    if (outTtlSeconds) *outTtlSeconds = store->ttlSeconds;

    store_unlock(store);
    return SESSION_STORE_OK;
}

session_store_err_t session_store_validate(session_store_t *store, const uint8_t token[MPP_TOKEN_SIZE], bool refreshTtl, int64_t *outUserId) {
    if (!store || !token || !outUserId) return SESSION_STORE_ERR_INVALID_ARG;
    store_lock(store);

    size_t idx = 0;
    session_entry_t *prev = NULL;
    session_entry_t *entry = find_entry(store, token, &idx, &prev);
    
    if (!entry) {
        store_unlock(store);
        return SESSION_STORE_ERR_NOT_FOUND;
    }

    uint64_t nowMs = get_now_ms(store);
    if (nowMs >= entry->expiresAtMs) {
        if (prev) {
            prev->next = entry->next;
        } else {
            store->buckets[idx] = entry->next;
        }
        store->count--;
        free_entry(entry);
        store_unlock(store);
        return SESSION_STORE_ERR_EXPIRED;
    }

    *outUserId = entry->userId;
    if (refreshTtl) {
        entry->expiresAtMs = compute_expires_at(nowMs, store->ttlSeconds);
        entry->lastTouchSeq = ++store->seqCounter;
    }

    store_unlock(store);
    return SESSION_STORE_OK;
}

session_store_err_t session_store_revoke(session_store_t *store, const uint8_t token[MPP_TOKEN_SIZE]) {
    if (!store || !token) return SESSION_STORE_ERR_INVALID_ARG;
    store_lock(store);

    size_t idx = 0;
    session_entry_t *prev = NULL;
    session_entry_t *entry = find_entry(store, token, &idx, &prev);
    if (!entry) {
        store_unlock(store);
        return SESSION_STORE_ERR_NOT_FOUND;
    }

    if (prev) {
        prev->next = entry->next;
    } else {
        store->buckets[idx] = entry->next;
    }
    
    store->count--;
    free_entry(entry);
    store_unlock(store);
    return SESSION_STORE_OK;
}

size_t session_store_count(session_store_t *store) {
    if (!store) return 0;
    store_lock(store);
    size_t count = store->count;
    store_unlock(store);
    return count;
}
