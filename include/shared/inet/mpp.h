/**
 * @file mpp.h
 * @brief interface du protocole MPP 2.0
 */
#ifndef INET_MPP_H
#define INET_MPP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "shared/inet/data.h"
#include "shared/inet/session.h"

#define MPP_MAGIC 0x5049U
#define MPP_VERSION 0x02U
#define MPP_HEADER_SIZE 8U
#define MPP_TOKEN_SIZE 16U
#define MPP_MAX_BODY_SIZE DATA_MAX_PACKET_SIZE

#define MPP_FLAG_IS_RESPONSE 0x01U
#define MPP_FLAG_HAS_TOKEN 0x02U
#define MPP_FLAG_RESERVED_MASK 0x0CU

/** @brief Codes d'erreur du protocole MPP */
typedef enum {
    MPP_OK = 0,
    MPP_ERR_INVALID_ARG = -1,
    MPP_ERR_ALLOC = -2,
    MPP_ERR_IO = -3,
    MPP_ERR_CLOSED = -4,
    MPP_ERR_BAD_VERSION = -5,
    MPP_ERR_BAD_FRAME = -6,
    MPP_ERR_PAYLOAD_TOO_LARGE = -7,
    MPP_ERR_BUFFER_TOO_SMALL = -8
} mpp_err_t;

/** @brief Codes d'opération MPP 2.0 */
typedef enum {
    // System
    MPP_OP_INVALID = 0x00,
    MPP_OP_PING = 0x01,

    // Session
    MPP_OP_REGISTER = 0x10,
    MPP_OP_LOGIN = 0x11,
    MPP_OP_LOGOUT = 0x12,
    
    // Musique
    MPP_OP_LIST_MUSIC = 0x20,
    MPP_OP_GET_MUSIC = 0x21,
    MPP_OP_CREATE_MUSIC = 0x22,
    MPP_OP_UPDATE_MUSIC = 0x23,
    MPP_OP_DELETE_MUSIC = 0x24,
    
    // Instrument
    MPP_OP_LIST_INSTRUMENT = 0x30,
    MPP_OP_GET_INSTRUMENT = 0x31,
    MPP_OP_CREATE_INSTRUMENT = 0x32,
    MPP_OP_UPDATE_INSTRUMENT = 0x33,
    MPP_OP_DELETE_INSTRUMENT = 0x34,
    
    // Sample
    MPP_OP_LIST_SAMPLE = 0x40,
    MPP_OP_GET_SAMPLE = 0x41,
    MPP_OP_UPLOAD_SAMPLE = 0x42,
    MPP_OP_DELETE_SAMPLE = 0x43
} mpp_opcode_t;

/** 
 * @brief Codes de statut des réponses MPP 2.0 
 */
typedef enum {
    MPP_STATUS_OK = 0x00,
    MPP_STATUS_CREATED = 0x01,

    MPP_STATUS_BAD_VERSION = 0x10,
    MPP_STATUS_BAD_FRAME = 0x11,
    MPP_STATUS_UNKNOWN_OPCODE = 0x12,
    MPP_STATUS_PAYLOAD_TOO_LARGE = 0x13,

    MPP_STATUS_UNAUTHORIZED = 0x20,
    MPP_STATUS_TOKEN_EXPIRED = 0x21,
    MPP_STATUS_INVALID_CREDENTIALS = 0x22,
    MPP_STATUS_CONFLICT_USER = 0x23,

    MPP_STATUS_NOT_FOUND = 0x30,
    MPP_STATUS_CONFLICT = 0x31,
    MPP_STATUS_INTERNAL_ERROR = 0xF0
} mpp_status_t;

/** 
 * @brief Structure représentant une requête MPP
 */
typedef struct {
    mpp_opcode_t opCode; //!< Code d'operation
    bool hasToken; //!< Indique si le jeton d'authentification est présent
    uint8_t token[MPP_TOKEN_SIZE]; //!< Jeton d'authentification
    uint8_t *body; //!< Corps de la requête (peut être NULL si bodyLen == 0)
    uint32_t bodyLen; //!< Taille du corps de la requête en octets
} mpp_request_t;

/** 
 * @brief Structure représentant une réponse MPP
 */
typedef struct {
    mpp_status_t status; //!< Code de statut de la réponse
    uint8_t *body; //!< Corps de la réponse (peut être NULL si bodyLen == 0)
    uint32_t bodyLen; //!< Taille du corps de la réponse en octets
} mpp_response_t;

/** 
 * @brief Curseur de lecture pour traiter un buffer binaire
 */
typedef struct {
    const uint8_t *data; 
    size_t size;
    size_t offset;
} mpp_reader_t;

/** 
 * @brief Curseur d'écriture binaire Big Endian 
 */
typedef struct {
    uint8_t *data;
    size_t capacity;
    size_t offset;
} mpp_writer_t;

/**
 * @brief Convertit un code d'erreur en une string
 * @param err Code d'erreur
 * @return String de l'erreur
 */
const char *mpp_strerror(mpp_err_t err);

/**
 * @brief Convertit un code d'opération en une string
 * @param opCode Code d'opération
 * @return string de l'opération
 */
const char *mpp_opcode_to_str(mpp_opcode_t opCode);

/**
 * @brief Convertit un code de statut MPP en string
 * @param status Code de statut
 * @return string du statut
 */
const char *mpp_status_to_str(mpp_status_t status);

/**
 * @brief Libère la mémoire allouée pour une requête MPP
 * @param req La requête MPP
 */
void mpp_request_destroy(mpp_request_t *req);

/**
 * @brief Libère le corps d'une réponse MPP
 * @param resp La réponse MPP
 */
void mpp_response_destroy(mpp_response_t *resp);

/**
 * @brief Sérialise et envoie une requête MPP
 * @param session La session active
 * @param req La requête à envoyer
 * @return MPP_OK en cas de succès, ou un code d'erreur négatif
 */
mpp_err_t mpp_send_request(session_t *session, const mpp_request_t *req);

/**
 * @brief Reçoit et valide une requête MPP
 * @param session La session active
 * @param outReq La requête de sortie initialisée à zéro puis remplie
 * @return MPP_OK en cas de succès, ou un code d'erreur négatif
 */
mpp_err_t mpp_recv_request(session_t *session, mpp_request_t *outReq);

/**
 * @brief Sérialise et envoie une réponse MPP sur une session TCP
 * @param session La session active
 * @param resp La réponse à envoyer
 * @return MPP_OK en cas de succès, ou un code d'erreur négatif
 */
mpp_err_t mpp_send_response(session_t *session, const mpp_response_t *resp);

/**
 * @brief Reçoit et valide une réponse MPP depuis une session TCP
 * @param session La session active
 * @param outResp La réponse de sortie initialisée à zéro puis remplie
 * @return MPP_OK en cas de succès, ou un code d'erreur négatif
 */
mpp_err_t mpp_recv_response(session_t *session, mpp_response_t *outResp);

/**
 * @brief Initialise un curseur de lecture
 * @param reader Curseur à initialiser
 * @param data Buffer source
 * @param size Taille du buffer en octets
 */
void mpp_reader_init(mpp_reader_t *reader, const uint8_t *data, size_t size);

/**
 * @brief Retourne le nombre d'octets restants à lire
 * @param reader Curseur de lecture
 * @return Octets restants
 */
size_t mpp_reader_remaining(const mpp_reader_t *reader);

/**
 * @brief Lit un entier non signé 8 bits
 * @param reader Curseur de lecture
 * @param outVal Valeur lue
 * @return MPP_OK en cas de succès, ou un code d'erreur négatif
 */
mpp_err_t mpp_read_u8(mpp_reader_t *reader, uint8_t *outVal);

/**
 * @brief Lit un entier non signé 16 bits
 * @param reader Curseur de lecture
 * @param outVal Valeur lue
 * @return MPP_OK en cas de succès, ou un code d'erreur négatif
 */
mpp_err_t mpp_read_u16(mpp_reader_t *reader, uint16_t *outVal);

/**
 * @brief Lit un entier non signé 32 bits
 * @param reader Curseur de lecture
 * @param outVal Valeur lue
 * @return MPP_OK en cas de succès, ou un code d'erreur négatif
 */
mpp_err_t mpp_read_u32(mpp_reader_t *reader, uint32_t *outVal);

/**
 * @brief Lit une séquence d'octets bruts
 * @param reader Curseur de lecture
 * @param outBuf Buffer destination
 * @param len Nombre d'octets à lire
 * @return MPP_OK en cas de succès, ou un code d'erreur négatif
 */
mpp_err_t mpp_read_bytes(mpp_reader_t *reader, void *outBuf, size_t len);

/**
 * @brief Lit une chaîne de caractère
 * @param reader Curseur de lecture
 * @param outBuf Buffer destination
 * @param outCap Capacité de outBuf en octets
 * @param outLen Longueur lue
 * @return MPP_OK en cas de succès, ou un code d'erreur négatif
 */
mpp_err_t mpp_read_str8(mpp_reader_t *reader, char *outBuf, size_t outCap, size_t *outLen);

/**
 * @brief Initialise un curseur d'écriture sur un tampon existant
 * @param writer Curseur à initialiser
 * @param data Buffer destination
 * @param capacity Capacité du buffer en octets
 */
void mpp_writer_init(mpp_writer_t *writer, uint8_t *data, size_t capacity);

/**
 * @brief Écrit un entier non signé 8 bits
 * @param writer Curseur d'écriture
 * @param val Valeur à écrire
 * @return MPP_OK en cas de succès, ou un code d'erreur négatif
 */
mpp_err_t mpp_write_u8(mpp_writer_t *writer, uint8_t val);

/**
 * @brief Écrit un entier non signé 16 bits
 * @param writer Curseur d'écriture
 * @param val Valeur à écrire
 * @return MPP_OK en cas de succès, ou un code d'erreur négatif
 */
mpp_err_t mpp_write_u16(mpp_writer_t *writer, uint16_t val);

/**
 * @brief Écrit un entier non signé 32 bits
 * @param writer Curseur d'écriture
 * @param val Valeur à écrire
 * @return MPP_OK en cas de succès, ou un code d'erreur négatif
 */
mpp_err_t mpp_write_u32(mpp_writer_t *writer, uint32_t val);

/**
 * @brief Écrit une séquence d'octets bruts
 * @param writer Curseur d'écriture
 * @param buf Buffer source
 * @param len Nombre d'octets à écrire
 * @return MPP_OK en cas de succès, ou un code d'erreur négatif
 */
mpp_err_t mpp_write_bytes(mpp_writer_t *writer, const void *buf, size_t len);

/**
 * @brief Écrit une chaîne de caractère
 * @param writer Curseur d'écriture
 * @param str Chaîne source
 * @param len Longueur en octets
 * @return MPP_OK en cas de succès, ou un code d'erreur négatif
 */
mpp_err_t mpp_write_str8(mpp_writer_t *writer, const char *str, size_t len);

#endif /* INET_MPP_H */
