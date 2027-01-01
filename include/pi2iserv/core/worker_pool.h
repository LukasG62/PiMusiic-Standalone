#ifndef PI2ISERV_CORE_WORKER_POOL_H
#define PI2ISERV_CORE_WORKER_POOL_H

#include <pthread.h>
#include <semaphore.h>
#include <stdbool.h>

#include "shared/core/fifo.h"
#include "shared/inet/session.h"

/**
 * @brief Callback de traitement d'une session cliente unique.
 * @param client Session TCP cliente .
 * @param userData Contexte utilisateur.
 */
typedef void (*worker_client_handler_fn)(session_t *client, void *userData);

/**
 * @brief Pool fixe de threads workers consommant des sessions clientes.
 */
typedef struct {
    fifo_t queue; /**< file des sessions en attente. */
    sem_t queueSem; /**< sémaphore des sessions disponibles. */
    sem_t activeLock; /**< mutex protégeant activeClients. */
    pthread_t *threads; /**< liste des workers */
    session_t **activeClients; /**< sessions clientes actives */
    worker_client_handler_fn handler; /**< callback de traitement */
    void *userData; /**< contexte transmis au callback */
    int startedCount; /**< nombre de workers démarrés. */
    volatile bool isRunning; /**< indique si le pool est en cours d'exécution. */
    bool queueInitialized; /**< indique si queue est initialisée. */
    bool queueSemInitialized; /**< indique si queueSem est initialisé. */
    bool activeLockInitialized; /**< indique si activeLock est initialisé. */
} worker_pool_t;

/**
 * @brief Initialise et démarre le pool de threads workers.
 * @param pool Pool à démarrer.
 * @param threadCount Nombre de threads workers (> 0).
 * @param handler Callback de traitement client obligatoire.
 * @param userData Contexte utilisateur optionnel transmis au callback.
 * @return true si succès, false en cas d'erreur.
 */
bool worker_pool_start(worker_pool_t *pool, int threadCount, worker_client_handler_fn handler, void *userData);

/**
 * @brief Enfile une session cliente pour traitement par un worker.
 * @param pool la pool de threads workers.
 * @param client session cliente
 * @return true si enfilée, false sinon
 * @warning En cas d'erreur, la session cliente n'est pas détruite et doit être libérée par l'appelant.
 */
bool worker_pool_push(worker_pool_t *pool, session_t *client);

/**
 * @brief Interrompt les sessions actives, joint les workers et vide la file.
 * @param pool Pool à arrêter.
 */
void worker_pool_stop(worker_pool_t *pool);

#endif
