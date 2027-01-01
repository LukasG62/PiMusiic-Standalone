/**
 * @file cmd_context.h
 * @brief Contexte transmis aux handlers de commandes MPP
 */
#ifndef PI2ISERV_COMMANDS_CMD_CONTEXT_H
#define PI2ISERV_COMMANDS_CMD_CONTEXT_H

#include "pi2iserv/core/session_store.h"
#include "pi2iserv/db/db_core.h"

/**
 * @brief Contexte transmis aux handlers de commandes MPP
 */
typedef struct {
    db_t *db; /**< Handle de base de données SQLite */
    session_store_t *sessions; /**< Store de sessions en mémoire */
} cmd_context_t;

#endif /* PI2ISERV_COMMANDS_CMD_CONTEXT_H */
