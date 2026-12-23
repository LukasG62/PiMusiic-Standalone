#include "pi2iserv/core/worker_pool.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

typedef struct {
    worker_pool_t *pool;
    int workerIndex;
} worker_arg_t;

// todo: move to a dedicated module shared/core/syscalls 
static int wait_sem_retry(sem_t *sem) {
    int ret;
    do {
        ret = sem_wait(sem);
    } while (ret < 0 && errno == EINTR);
    return ret;
}

static void *worker_thread_run(void *arg) {
    if (!arg) return NULL;

    worker_arg_t *workerArg = (worker_arg_t *)arg;
    worker_pool_t *pool = workerArg->pool;
    if (!pool) return NULL;

    int workerIndex = workerArg->workerIndex;
    free(workerArg);
    while (pool->isRunning) {
        if (wait_sem_retry(&pool->queueSem) < 0) {
            if (!pool->isRunning) break;
            continue;
        }
        if (!pool->isRunning) break;

        session_t *client = fifo_pop(&pool->queue);
        if (!client) continue;

        if (wait_sem_retry(&pool->activeLock) == 0) {
            pool->activeClients[workerIndex] = client;
            sem_post(&pool->activeLock);
        }

        pool->handler(client, pool->userData);

        if (wait_sem_retry(&pool->activeLock) == 0) {
            pool->activeClients[workerIndex] = NULL;
            sem_post(&pool->activeLock);
        }
        session_destroy(client);
    }
    return NULL;
}

bool worker_pool_start(worker_pool_t *pool, int threadCount, worker_client_handler_fn handler, void *userData) {
    if (!pool) return false;

    memset(pool, 0, sizeof(*pool));
    if (threadCount <= 0 || !handler) return false;

    fifo_init(&pool->queue);
    pool->queueInitialized = true;

    if (sem_init(&pool->queueSem, 0, 0) < 0) {
        worker_pool_stop(pool);
        return false;
    }
    pool->queueSemInitialized = true;

    if (sem_init(&pool->activeLock, 0, 1) < 0) {
        worker_pool_stop(pool);
        return false;
    }
    pool->activeLockInitialized = true;

    pool->threads = calloc((size_t)threadCount, sizeof(pthread_t));
    pool->activeClients = calloc((size_t)threadCount, sizeof(session_t *));
    if (!pool->threads || !pool->activeClients) {
        worker_pool_stop(pool);
        return false;
    }

    pool->handler = handler;
    pool->userData = userData;
    pool->isRunning = true;

    for (int i = 0; i < threadCount; i++) {
        worker_arg_t *arg = malloc(sizeof(worker_arg_t));
        if (!arg) {
            worker_pool_stop(pool);
            return false;
        }
        arg->pool = pool;
        arg->workerIndex = i;

        if (pthread_create(&pool->threads[i], NULL, worker_thread_run, arg) != 0) {
            free(arg);
            worker_pool_stop(pool);
            return false;
        }
        pool->startedCount++;
    }
    return true;
}

bool worker_pool_push(worker_pool_t *pool, session_t *client) {
    if (!pool || !client || !pool->isRunning || !pool->queueInitialized || !pool->queueSemInitialized) return false;
    fifo_push(&pool->queue, client);
    sem_post(&pool->queueSem);
    return true;
}

void worker_pool_stop(worker_pool_t *pool) {
    if (!pool) return;
    
    pool->isRunning = false;
    if (pool->activeLockInitialized && pool->activeClients) {
        if (wait_sem_retry(&pool->activeLock) == 0) {
            for (int i = 0; i < pool->startedCount; i++) {
                if (pool->activeClients[i] && pool->activeClients[i]->fd >= 0) {
                    shutdown(pool->activeClients[i]->fd, SHUT_RDWR);
                }
            }
            sem_post(&pool->activeLock);
        }
    }

    if (pool->queueSemInitialized) {
        for (int i = 0; i < pool->startedCount; i++) {
            sem_post(&pool->queueSem);
        }
    }

    if (pool->threads) {
        for (int i = 0; i < pool->startedCount; i++) {
            pthread_join(pool->threads[i], NULL);
        }
    }

    if (pool->queueInitialized) {
        session_t *pending = NULL;
        while ((pending = fifo_pop(&pool->queue)) != NULL) {
            session_destroy(pending);
        }
    }

    free(pool->threads);
    pool->threads = NULL;
    free(pool->activeClients);
    pool->activeClients = NULL;
    pool->startedCount = 0;

    if (pool->queueSemInitialized) {
        sem_destroy(&pool->queueSem);
        pool->queueSemInitialized = false;
    }
    if (pool->activeLockInitialized) {
        sem_destroy(&pool->activeLock);
        pool->activeLockInitialized = false;
    }
    if (pool->queueInitialized) {
        fifo_destroy(&pool->queue);
        pool->queueInitialized = false;
    }
}
