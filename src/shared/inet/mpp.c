#include "shared/inet/mpp.h"

#include <stdlib.h>
#include <string.h>

#define MPP_STACK_FRAME_SIZE 512U

#define MPP_BE_BYTE(val, shift) ((uint8_t)(((uint32_t)(val) >> (unsigned)(shift)) & 0xFFU))
#define MPP_BE_PART(src, idx, shift) ((uint32_t)(src)[(idx)] << (unsigned)(shift))

/**
 * @brief Écrit un entier non signé 16 bits en Big Endian
 * @param dst Buffer destination
 * @param val Valeur à écrire
 * @return void
 */
static void write_u16_be(uint8_t *dst, uint16_t val) {
    dst[0] = MPP_BE_BYTE(val, 8);
    dst[1] = MPP_BE_BYTE(val, 0);
}

/**
 * @brief Écrit un entier non signé 32 bits en Big Endian
 * @param dst Buffer destination
 * @param val Valeur à écrire
 * @return void
 */
static void write_u32_be(uint8_t *dst, uint32_t val) {
    dst[0] = MPP_BE_BYTE(val, 24);
    dst[1] = MPP_BE_BYTE(val, 16);
    dst[2] = MPP_BE_BYTE(val, 8);
    dst[3] = MPP_BE_BYTE(val, 0);
}

/**
 * @brief Lit un entier non signé 16 bits en Big Endian
 * @param src Buffer source
 * @return Valeur lue
 */
static uint16_t read_u16_be(const uint8_t *src) {
    return (uint16_t)(MPP_BE_PART(src, 0, 8) | MPP_BE_PART(src, 1, 0));
}

/**
 * @brief Lit un entier non signé 32 bits en Big Endian
 * @param src Buffer source
 * @return Valeur lue
 */
static uint32_t read_u32_be(const uint8_t *src) {
    return MPP_BE_PART(src, 0, 24) |
           MPP_BE_PART(src, 1, 16) |
           MPP_BE_PART(src, 2, 8) |
           MPP_BE_PART(src, 3, 0);
}

/**
 * @brief Encode l'en-tête MPP un buffer
 * @param out Buffer destination (doit avoir au moins MPP_HEADER_SIZE octets)
 * @param flags Drapeaux MPP (MPP_FLAG_*)
 * @param code Code d'opération MPP
 * @param bodyLen Taille du corps de la requête/réponse en octets
 * @return void
 */
static void encode_header(uint8_t out[MPP_HEADER_SIZE], uint8_t flags, uint8_t code, uint32_t bodyLen) {
    write_u16_be(out, MPP_MAGIC);
    out[2] = (uint8_t)(((MPP_VERSION & 0x0FU) << 4) | (flags & 0x0FU));
    out[3] = code;
    write_u32_be(out + 4, bodyLen);
}

/**
 * @brief lit un en-tête MPP depuis un buffer et valide sa structure
 * @param in Buffer source (doit avoir au moins MPP_HEADER_SIZE octets)
 * @param expectResponse Vrai si on attend un en-tête de réponse, faux pour une requête
 * @param outHasToken Vrai si le drapeau MPP_FLAG_HAS_TOKEN est présent
 * @return Code d'erreur MPP
 */
static mpp_err_t decode_header(const uint8_t in[MPP_HEADER_SIZE], bool expectResponse, bool *outHasToken, uint8_t *outCode, uint32_t *outBodyLen) {
    uint16_t magic = read_u16_be(in);
    uint8_t version = (uint8_t)((in[2] >> 4) & 0x0FU);
    uint8_t flags = (uint8_t)(in[2] & 0x0FU);
    uint8_t code = in[3];
    uint32_t bodyLen = read_u32_be(in + 4);

    if (magic != MPP_MAGIC) return MPP_ERR_BAD_FRAME;
    if (version != MPP_VERSION) return MPP_ERR_BAD_VERSION;
    if ((flags & MPP_FLAG_RESERVED_MASK) != 0U) return MPP_ERR_BAD_FRAME;
    if ((flags & MPP_FLAG_IS_RESPONSE) && (flags & MPP_FLAG_HAS_TOKEN)) return MPP_ERR_BAD_FRAME;
    if (((flags & MPP_FLAG_IS_RESPONSE) != 0U) != expectResponse) return MPP_ERR_BAD_FRAME;
    if (bodyLen > MPP_MAX_BODY_SIZE) return MPP_ERR_PAYLOAD_TOO_LARGE;

    *outHasToken = (flags & MPP_FLAG_HAS_TOKEN) != 0U;
    *outCode = code;
    *outBodyLen = bodyLen;
    return MPP_OK;
}

/**
 * @brief Sérialise et envoie un frame MPP sur une session TCP
 * @param session la session active
 * @param flags Drapeaux MPP (MPP_FLAG_*)
 * @param code Code d'opération MPP
 * @param token Token d'authentification (16 octets) ou NULL si non
 * @param body Corps de la requête/réponse (peut être NULL si bodyLen == 0)
 * @param bodyLen Taille du corps en octets
 * @return MPP_OK en cas de succès, ou un code d'erreur négatif
 */
static mpp_err_t send_frame(session_t *session, uint8_t flags, uint8_t code, const uint8_t *token, const uint8_t *body, uint32_t bodyLen) {
    if (bodyLen > MPP_MAX_BODY_SIZE) return MPP_ERR_PAYLOAD_TOO_LARGE;
    if (bodyLen > 0 && !body) return MPP_ERR_INVALID_ARG;

    size_t prefixLen = MPP_HEADER_SIZE + (token ? MPP_TOKEN_SIZE : 0U);
    size_t totalLen = prefixLen + (size_t)bodyLen;

    uint8_t stackBuf[MPP_STACK_FRAME_SIZE];
    uint8_t *heapBuf = NULL;
    uint8_t *frameBuf = stackBuf;

    if (totalLen > sizeof(stackBuf)) {
        heapBuf = malloc(totalLen);
        if (!heapBuf) return MPP_ERR_ALLOC;
        frameBuf = heapBuf;
    }

    encode_header(frameBuf, flags, code, bodyLen);
    if (token) memcpy(frameBuf + MPP_HEADER_SIZE, token, MPP_TOKEN_SIZE);
    if (bodyLen > 0) memcpy(frameBuf + prefixLen, body, bodyLen);

    inet_err_t ioErr = data_send(session, frameBuf, totalLen);
    free(heapBuf);

    if (ioErr == INET_OK) return MPP_OK;
    if (ioErr == INET_ERR_INVALID_ARG) return MPP_ERR_INVALID_ARG;
    return MPP_ERR_IO;
}

/**
 * @brief Vérifie si un curseur de lecture est valide
 * @return true si le curseur est valide, false sinon
 */
static bool reader_is_valid(const mpp_reader_t *reader) {
    return reader && (reader->data || reader->size == 0);
}

/**
 * @brief Vérifie si un curseur d'écriture est valide
 * @return true si le curseur est valide, false sinon
 */
static bool writer_is_valid(const mpp_writer_t *writer) {
    return writer && (writer->data || writer->capacity == 0);
}

/**
 * @brief Retourne le nombre d'octets restants à écrire
 * @param writer Curseur d'écriture
 * @return Octets restants
 */
static size_t writer_remaining(const mpp_writer_t *writer) {
    if (!writer || writer->offset >= writer->capacity) return 0;
    return writer->capacity - writer->offset;
}

const char *mpp_strerror(mpp_err_t err) {
    switch (err) {
        case MPP_OK: return "Success";
        case MPP_ERR_INVALID_ARG: return "Invalid argument";
        case MPP_ERR_ALLOC: return "Out of memory";
        case MPP_ERR_IO: return "Network I/O error";
        case MPP_ERR_CLOSED: return "Connection closed";
        case MPP_ERR_BAD_VERSION: return "Unsupported protocol version";
        case MPP_ERR_BAD_FRAME: return "Malformed MPP frame";
        case MPP_ERR_PAYLOAD_TOO_LARGE: return "Payload too large";
        case MPP_ERR_BUFFER_TOO_SMALL: return "Buffer too small";
        default: return "Unknown MPP error";
    }
}

const char *mpp_opcode_to_str(mpp_opcode_t opCode) {
    switch (opCode) {
        case MPP_OP_INVALID: return "INVALID";
        case MPP_OP_PING: return "PING";
        
        case MPP_OP_REGISTER: return "REGISTER";
        case MPP_OP_LOGIN: return "LOGIN";
        case MPP_OP_LOGOUT: return "LOGOUT";
        
        case MPP_OP_LIST_MUSIC: return "LIST_MUSIC";
        case MPP_OP_GET_MUSIC: return "GET_MUSIC";
        case MPP_OP_CREATE_MUSIC: return "CREATE_MUSIC";
        case MPP_OP_UPDATE_MUSIC: return "UPDATE_MUSIC";
        case MPP_OP_DELETE_MUSIC: return "DELETE_MUSIC";
        
        case MPP_OP_LIST_INSTRUMENT: return "LIST_INSTRUMENT";
        case MPP_OP_GET_INSTRUMENT: return "GET_INSTRUMENT";
        case MPP_OP_CREATE_INSTRUMENT: return "CREATE_INSTRUMENT";
        case MPP_OP_UPDATE_INSTRUMENT: return "UPDATE_INSTRUMENT";
        case MPP_OP_DELETE_INSTRUMENT: return "DELETE_INSTRUMENT";
        
        case MPP_OP_LIST_SAMPLE: return "LIST_SAMPLE";
        case MPP_OP_GET_SAMPLE: return "GET_SAMPLE";
        case MPP_OP_UPLOAD_SAMPLE: return "UPLOAD_SAMPLE";
        case MPP_OP_DELETE_SAMPLE: return "DELETE_SAMPLE";
        
        default: return "UNKNOWN_OPCODE";
    }
}

const char *mpp_status_to_str(mpp_status_t status) {
    switch (status) {
        case MPP_STATUS_OK: return "OK";
        case MPP_STATUS_CREATED: return "CREATED";
        
        case MPP_STATUS_BAD_VERSION: return "BAD_VERSION";
        case MPP_STATUS_BAD_FRAME: return "BAD_FRAME";
        case MPP_STATUS_UNKNOWN_OPCODE: return "UNKNOWN_OPCODE";
        case MPP_STATUS_PAYLOAD_TOO_LARGE: return "PAYLOAD_TOO_LARGE";
        
        case MPP_STATUS_UNAUTHORIZED: return "UNAUTHORIZED";
        case MPP_STATUS_TOKEN_EXPIRED: return "TOKEN_EXPIRED";
        case MPP_STATUS_INVALID_CREDENTIALS: return "INVALID_CREDENTIALS";
        case MPP_STATUS_CONFLICT_USER: return "CONFLICT_USER";
        
        case MPP_STATUS_NOT_FOUND: return "NOT_FOUND";
        case MPP_STATUS_CONFLICT: return "CONFLICT";
        case MPP_STATUS_INTERNAL_ERROR: return "INTERNAL_ERROR";
        
        default: return "UNKNOWN_STATUS";
    }
}

void mpp_request_destroy(mpp_request_t *req) {
    if (!req) return;
    free(req->body);
    req->body = NULL;
    req->bodyLen = 0;
    req->hasToken = false;
    memset(req->token, 0, sizeof(req->token));
}

void mpp_response_destroy(mpp_response_t *resp) {
    if (!resp) return;
    free(resp->body);
    resp->body = NULL;
    resp->bodyLen = 0;
}

mpp_err_t mpp_send_request(session_t *session, const mpp_request_t *req) {
    if (!session || session->fd < 0 || session->mode != SESSION_MODE_TCP || !req) return MPP_ERR_INVALID_ARG;
    uint8_t flags = req->hasToken ? MPP_FLAG_HAS_TOKEN : 0U;
    return send_frame(session, flags, (uint8_t)req->opCode, req->hasToken ? req->token : NULL, req->body, req->bodyLen);
}

mpp_err_t mpp_recv_request(session_t *session, mpp_request_t *outReq) {
    if (outReq) memset(outReq, 0, sizeof(*outReq));
    if (!session || session->fd < 0 || session->mode != SESSION_MODE_TCP || !outReq) return MPP_ERR_INVALID_ARG;

    uint8_t header[MPP_HEADER_SIZE];
    size_t received = 0;
    inet_err_t ioErr = data_recv(session, header, MPP_HEADER_SIZE, &received);

    if (ioErr == INET_ERR_CLOSED) return received == 0 ? MPP_ERR_CLOSED : MPP_ERR_BAD_FRAME;
    if (ioErr != INET_OK) return MPP_ERR_IO;

    bool hasToken = false;
    uint8_t opCode = 0;
    uint32_t bodyLen = 0;
    mpp_err_t err = decode_header(header, false, &hasToken, &opCode, &bodyLen);
    
    if (err != MPP_OK) return err;

    uint8_t token[MPP_TOKEN_SIZE] = {0};
    if (hasToken) {
        ioErr = data_recv(session, token, MPP_TOKEN_SIZE, NULL);
        if (ioErr == INET_ERR_CLOSED) return MPP_ERR_BAD_FRAME;
        if (ioErr != INET_OK) return MPP_ERR_IO;
    }

    uint8_t *body = NULL;
    if (bodyLen > 0) {
        body = malloc(bodyLen);
        if (!body) return MPP_ERR_ALLOC;

        ioErr = data_recv(session, body, bodyLen, NULL);
        if (ioErr != INET_OK) {
            free(body);
            return ioErr == INET_ERR_CLOSED ? MPP_ERR_BAD_FRAME : MPP_ERR_IO;
        }
    }

    outReq->opCode = (mpp_opcode_t)opCode;
    outReq->hasToken = hasToken;
    if (hasToken) memcpy(outReq->token, token, MPP_TOKEN_SIZE);
    outReq->body = body;
    outReq->bodyLen = bodyLen;
    return MPP_OK;
}

mpp_err_t mpp_send_response(session_t *session, const mpp_response_t *resp) {
    if (!session || session->fd < 0 || session->mode != SESSION_MODE_TCP || !resp) return MPP_ERR_INVALID_ARG;
    return send_frame(session, MPP_FLAG_IS_RESPONSE, (uint8_t)resp->status, NULL, resp->body, resp->bodyLen);
}

mpp_err_t mpp_recv_response(session_t *session, mpp_response_t *outResp) {
    if (outResp) memset(outResp, 0, sizeof(*outResp));
    if (!session || session->fd < 0 || session->mode != SESSION_MODE_TCP || !outResp) return MPP_ERR_INVALID_ARG;

    uint8_t header[MPP_HEADER_SIZE];
    size_t received = 0;
    inet_err_t ioErr = data_recv(session, header, MPP_HEADER_SIZE, &received);
    
    if (ioErr == INET_ERR_CLOSED) return received == 0 ? MPP_ERR_CLOSED : MPP_ERR_BAD_FRAME;
    if (ioErr != INET_OK) return MPP_ERR_IO;

    bool hasToken = false;
    uint8_t status = 0;
    uint32_t bodyLen = 0;
    mpp_err_t err = decode_header(header, true, &hasToken, &status, &bodyLen);
    if (err != MPP_OK) return err;

    uint8_t *body = NULL;
    if (bodyLen > 0) {
        body = malloc(bodyLen);
        if (!body) return MPP_ERR_ALLOC;

        ioErr = data_recv(session, body, bodyLen, NULL);
        if (ioErr != INET_OK) {
            free(body);
            return ioErr == INET_ERR_CLOSED ? MPP_ERR_BAD_FRAME : MPP_ERR_IO;
        }
    }

    outResp->status = (mpp_status_t)status;
    outResp->body = body;
    outResp->bodyLen = bodyLen;
    return MPP_OK;
}

void mpp_reader_init(mpp_reader_t *reader, const uint8_t *data, size_t size) {
    if (!reader) return;
    reader->data = data;
    reader->size = size;
    reader->offset = 0;
}

size_t mpp_reader_remaining(const mpp_reader_t *reader) {
    if (!reader || reader->offset >= reader->size) return 0;
    return reader->size - reader->offset;
}

mpp_err_t mpp_read_u8(mpp_reader_t *reader, uint8_t *outVal) {
    if (!reader_is_valid(reader) || !outVal) return MPP_ERR_INVALID_ARG;
    if (mpp_reader_remaining(reader) < 1) return MPP_ERR_BAD_FRAME;
    *outVal = reader->data[reader->offset];
    reader->offset += 1;
    return MPP_OK;
}

mpp_err_t mpp_read_u16(mpp_reader_t *reader, uint16_t *outVal) {
    if (!reader_is_valid(reader) || !outVal) return MPP_ERR_INVALID_ARG;
    if (mpp_reader_remaining(reader) < 2) return MPP_ERR_BAD_FRAME;
    *outVal = read_u16_be(reader->data + reader->offset);
    reader->offset += 2;
    return MPP_OK;
}

mpp_err_t mpp_read_u32(mpp_reader_t *reader, uint32_t *outVal) {
    if (!reader_is_valid(reader) || !outVal) return MPP_ERR_INVALID_ARG;
    if (mpp_reader_remaining(reader) < 4) return MPP_ERR_BAD_FRAME;
    *outVal = read_u32_be(reader->data + reader->offset);
    reader->offset += 4;
    return MPP_OK;
}

mpp_err_t mpp_read_bytes(mpp_reader_t *reader, void *outBuf, size_t len) {
    if (!reader_is_valid(reader) || (!outBuf && len > 0)) return MPP_ERR_INVALID_ARG;
    if (len > mpp_reader_remaining(reader)) return MPP_ERR_BAD_FRAME;
    if (len == 0) return MPP_OK;
    memcpy(outBuf, reader->data + reader->offset, len);
    reader->offset += len;
    return MPP_OK;
}

mpp_err_t mpp_read_str8(mpp_reader_t *reader, char *outBuf, size_t outCap, size_t *outLen) {
    if (!reader_is_valid(reader) || !outBuf) return MPP_ERR_INVALID_ARG;
    if (mpp_reader_remaining(reader) < 1) return MPP_ERR_BAD_FRAME;

    size_t len = reader->data[reader->offset];
    if (len > mpp_reader_remaining(reader) - 1) return MPP_ERR_BAD_FRAME;

    const uint8_t *strData = reader->data + reader->offset + 1;
    if (len > 0 && memchr(strData, '\0', len) != NULL) return MPP_ERR_BAD_FRAME;
    if (outCap <= len) return MPP_ERR_BUFFER_TOO_SMALL;

    if (len > 0) memcpy(outBuf, strData, len);
    outBuf[len] = '\0';
    if (outLen) *outLen = len;
    reader->offset += 1 + len;
    return MPP_OK;
}

void mpp_writer_init(mpp_writer_t *writer, uint8_t *data, size_t capacity) {
    if (!writer) return;
    writer->data = data;
    writer->capacity = capacity;
    writer->offset = 0;
}

mpp_err_t mpp_write_u8(mpp_writer_t *writer, uint8_t val) {
    if (!writer_is_valid(writer)) return MPP_ERR_INVALID_ARG;
    if (writer_remaining(writer) < 1) return MPP_ERR_BUFFER_TOO_SMALL;
    writer->data[writer->offset] = val;
    writer->offset += 1;
    return MPP_OK;
}

mpp_err_t mpp_write_u16(mpp_writer_t *writer, uint16_t val) {
    if (!writer_is_valid(writer)) return MPP_ERR_INVALID_ARG;
    if (writer_remaining(writer) < 2) return MPP_ERR_BUFFER_TOO_SMALL;
    write_u16_be(writer->data + writer->offset, val);
    writer->offset += 2;
    return MPP_OK;
}

mpp_err_t mpp_write_u32(mpp_writer_t *writer, uint32_t val) {
    if (!writer_is_valid(writer)) return MPP_ERR_INVALID_ARG;
    if (writer_remaining(writer) < 4) return MPP_ERR_BUFFER_TOO_SMALL;
    write_u32_be(writer->data + writer->offset, val);
    writer->offset += 4;
    return MPP_OK;
}

mpp_err_t mpp_write_bytes(mpp_writer_t *writer, const void *buf, size_t len) {
    if (!writer_is_valid(writer) || (!buf && len > 0)) return MPP_ERR_INVALID_ARG;
    if (len > writer_remaining(writer)) return MPP_ERR_BUFFER_TOO_SMALL;
    if (len == 0) return MPP_OK;
    memcpy(writer->data + writer->offset, buf, len);
    writer->offset += len;
    return MPP_OK;
}

mpp_err_t mpp_write_str8(mpp_writer_t *writer, const char *str, size_t len) {
    if (!writer_is_valid(writer) || (!str && len > 0) || len > UINT8_MAX) return MPP_ERR_INVALID_ARG;
    if (len > 0 && memchr(str, '\0', len) != NULL) return MPP_ERR_INVALID_ARG;
    if (1 + len > writer_remaining(writer)) return MPP_ERR_BUFFER_TOO_SMALL;

    writer->data[writer->offset] = (uint8_t)len;
    if (len > 0) memcpy(writer->data + writer->offset + 1, str, len);
    writer->offset += 1 + len;
    return MPP_OK;
}
