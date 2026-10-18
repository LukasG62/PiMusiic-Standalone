/**
 * @file session.c
 * @brief Implémentation de la gestion des sessions
 * @author Lukas Grando
 * @version 2.0
 */
#include "shared/inet/session.h"

#include <errno.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/**
 * @brief Interroge getsockname() pour renseigner localIp et localPort de la session
 * @param fd Descripteur de fichier de la socket
 * @param session Session à mettre à jour
 * @return INET_OK en cas de succès, ou INET_ERR_SOCKET en cas d'erreur
 */
static inet_err_t update_local_address(int fd, session_t *session) {
    struct sockaddr_in localAddr;
    socklen_t addrLen = sizeof(localAddr);
    memset(&localAddr, 0, sizeof(localAddr));

    if (getsockname(fd, (struct sockaddr *)&localAddr, &addrLen) < 0) {
        return INET_ERR_SOCKET;
    }

    if (!inet_ntop(AF_INET, &localAddr.sin_addr, session->localIp, sizeof(session->localIp))) {
        return INET_ERR_SOCKET;
    }

    session->localPort = ntohs(localAddr.sin_port);
    return INET_OK;
}

/**
 * @brief Convertit un code d'erreur réseau en chaîne descriptive constante
 * @param err Code d'erreur réseau à convertir
 * @return Chaîne de caractères constante décrivant l'erreur
 */
const char *inet_strerror(inet_err_t err) {
    switch (err) {
        case INET_OK:
            return "Success";
        case INET_ERR_INVALID_ARG:
            return "Invalid argument";
        case INET_ERR_ALLOC:
            return "Memory allocation failed";
        case INET_ERR_SOCKET:
            return "Socket creation or configuration failed";
        case INET_ERR_BIND:
            return "Failed to bind socket to address/port";
        case INET_ERR_LISTEN:
            return "Failed to listen on socket";
        case INET_ERR_CONNECT:
            return "Failed to connect to remote peer";
        case INET_ERR_ACCEPT:
            return "Failed to accept incoming connection";
        case INET_ERR_CLOSED:
            return "Connection closed by peer";
        case INET_ERR_IO:
            return "Network I/O error";
        case INET_ERR_MODE:
            return "Operation not supported for current session mode";
        case INET_ERR_TOO_LARGE:
            return "Message or packet exceeds maximum allowed size";
        default:
            return "Unknown network error";
    }
}

/**
 * @brief Crée et démarre un serveur TCP en écoute
 * @param ipAddress Adresse IPv4 locale d'écoute
 * @param port Port local d'écoute
 * @param maxClients Taille maximale de la file d'attente de connexions
 * @param outServer Pointeur de sortie recevant la session serveur allouée
 * @return INET_OK en cas de succès, ou un code d'erreur négatif (inet_err_t)
 */
inet_err_t session_listen(const char *ipAddress, uint16_t port, int maxClients, session_t **outServer) {
    if (outServer) {
        *outServer = NULL;
    }
    if (!ipAddress || !outServer || maxClients <= 0) {
        return INET_ERR_INVALID_ARG;
    }

    struct sockaddr_in servAddr;
    memset(&servAddr, 0, sizeof(servAddr));
    servAddr.sin_family = AF_INET;
    servAddr.sin_port = htons(port);

    if (inet_pton(AF_INET, ipAddress, &servAddr.sin_addr) <= 0) {
        return INET_ERR_INVALID_ARG;
    }

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return INET_ERR_SOCKET;
    }

    int optVal = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &optVal, sizeof(optVal)) < 0) {
        close(fd);
        return INET_ERR_SOCKET;
    }

    if (bind(fd, (struct sockaddr *)&servAddr, sizeof(servAddr)) < 0) {
        close(fd);
        return INET_ERR_BIND;
    }

    if (listen(fd, maxClients) < 0) {
        close(fd);
        return INET_ERR_LISTEN;
    }

    session_t *server = calloc(1, sizeof(session_t));
    if (!server) {
        close(fd);
        return INET_ERR_ALLOC;
    }

    server->fd = fd;
    server->mode = SESSION_MODE_TCP;
    server->peerIp[0] = '\0';
    server->peerPort = 0;
    server->hasPeer = false;

    inet_err_t err = update_local_address(fd, server);
    if (err != INET_OK) {
        session_destroy(server);
        return err;
    }

    *outServer = server;
    return INET_OK;
}

/**
 * @brief Accepte une connexion entrante sur un serveur TCP en écoute
 * @param server Session serveur TCP en écoute
 * @param outClient Pointeur de sortie recevant la session cliente allouée
 * @return INET_OK en cas de succès, ou un code d'erreur négatif
 */
inet_err_t session_accept(session_t *server, session_t **outClient) {
    if (outClient) {
        *outClient = NULL;
    }
    if (!server || !outClient || server->fd < 0) {
        return INET_ERR_INVALID_ARG;
    }
    if (server->mode != SESSION_MODE_TCP) {
        return INET_ERR_MODE;
    }

    struct sockaddr_in clientAddr;
    socklen_t addrLen = sizeof(clientAddr);
    int clientFd;

    do {
        memset(&clientAddr, 0, sizeof(clientAddr));
        addrLen = sizeof(clientAddr);
        clientFd = accept(server->fd, (struct sockaddr *)&clientAddr, &addrLen);
    } while (clientFd < 0 && errno == EINTR);

    if (clientFd < 0) {
        return INET_ERR_ACCEPT;
    }

    session_t *client = calloc(1, sizeof(session_t));
    if (!client) {
        close(clientFd);
        return INET_ERR_ALLOC;
    }

    client->fd = clientFd;
    client->mode = SESSION_MODE_TCP;

    if (!inet_ntop(AF_INET, &clientAddr.sin_addr, client->peerIp, sizeof(client->peerIp))) {
        session_destroy(client);
        return INET_ERR_ACCEPT;
    }
    client->peerPort = ntohs(clientAddr.sin_port);
    client->hasPeer = true;

    inet_err_t err = update_local_address(clientFd, client);
    if (err != INET_OK) {
        session_destroy(client);
        return err;
    }

    *outClient = client;
    return INET_OK;
}

/**
 * @brief Établit une connexion TCP vers un serveur distant
 * @param ipAddress Adresse IPv4 du serveur distant
 * @param port Port du serveur distant
 * @param outClient Pointeur de sortie recevant la session cliente allouée
 * @return INET_OK en cas de succès, ou un code d'erreur négatif
 */
inet_err_t session_connect(const char *ipAddress, uint16_t port, session_t **outClient) {
    if (outClient) {
        *outClient = NULL;
    }
    if (!ipAddress || !outClient) {
        return INET_ERR_INVALID_ARG;
    }

    struct sockaddr_in servAddr;
    memset(&servAddr, 0, sizeof(servAddr));
    servAddr.sin_family = AF_INET;
    servAddr.sin_port = htons(port);

    if (inet_pton(AF_INET, ipAddress, &servAddr.sin_addr) <= 0) {
        return INET_ERR_INVALID_ARG;
    }

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return INET_ERR_SOCKET;
    }

    int ret;
    do {
        ret = connect(fd, (struct sockaddr *)&servAddr, sizeof(servAddr));
    } while (ret < 0 && errno == EINTR);

    if (ret < 0) {
        close(fd);
        return INET_ERR_CONNECT;
    }

    session_t *client = calloc(1, sizeof(session_t));
    if (!client) {
        close(fd);
        return INET_ERR_ALLOC;
    }

    client->fd = fd;
    client->mode = SESSION_MODE_TCP;
    strncpy(client->peerIp, ipAddress, sizeof(client->peerIp) - 1);
    client->peerIp[sizeof(client->peerIp) - 1] = '\0';
    client->peerPort = port;
    client->hasPeer = true;

    inet_err_t err = update_local_address(fd, client);
    if (err != INET_OK) {
        session_destroy(client);
        return err;
    }

    *outClient = client;
    return INET_OK;
}

/**
 * @brief Crée une session UDP à une adresse/port local
 * @param bindIp Adresse IPv4 locale à laquelle attacher la socket
 * @param bindPort Port local d'attachement
 * @param outSession Pointeur de sortie recevant la session UDP allouée
 * @return INET_OK en cas de succès, ou un code d'erreur négatif
 */
inet_err_t session_create_udp(const char *bindIp, uint16_t bindPort, session_t **outSession) {
    if (outSession) {
        *outSession = NULL;
    }
    if (!outSession) {
        return INET_ERR_INVALID_ARG;
    }

    struct sockaddr_in localAddr;
    memset(&localAddr, 0, sizeof(localAddr));
    if (bindIp) {
        localAddr.sin_family = AF_INET;
        localAddr.sin_port = htons(bindPort);
        if (inet_pton(AF_INET, bindIp, &localAddr.sin_addr) <= 0) {
            return INET_ERR_INVALID_ARG;
        }
    }

    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        return INET_ERR_SOCKET;
    }

    if (bindIp) {
        int optVal = 1;
        if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &optVal, sizeof(optVal)) < 0) {
            close(fd);
            return INET_ERR_SOCKET;
        }
        if (bind(fd, (struct sockaddr *)&localAddr, sizeof(localAddr)) < 0) {
            close(fd);
            return INET_ERR_BIND;
        }
    }

    session_t *session = calloc(1, sizeof(session_t));
    if (!session) {
        close(fd);
        return INET_ERR_ALLOC;
    }

    session->fd = fd;
    session->mode = SESSION_MODE_UDP;
    session->peerIp[0] = '\0';
    session->peerPort = 0;
    session->hasPeer = false;

    if (bindIp) {
        inet_err_t err = update_local_address(fd, session);
        if (err != INET_OK) {
            session_destroy(session);
            return err;
        }
    } else {
        strncpy(session->localIp, "0.0.0.0", sizeof(session->localIp) - 1);
        session->localIp[sizeof(session->localIp) - 1] = '\0';
        session->localPort = 0;
    }

    *outSession = session;
    return INET_OK;
}

/**
 * @brief Définit ou met à jour le pair distant par défaut d'une session
 * @param session Session réseau à mettre à jour
 * @param peerIp Adresse IPv4 du pair distant
 * @param peerPort Port du pair distant
 * @return INET_OK en cas de succès, ou INET_ERR_INVALID_ARG si les paramètres sont invalides
 */
inet_err_t session_set_peer(session_t *session, const char *peerIp, uint16_t peerPort) {
    if (!session || !peerIp) {
        return INET_ERR_INVALID_ARG;
    }

    struct in_addr addr;
    if (inet_pton(AF_INET, peerIp, &addr) <= 0) {
        return INET_ERR_INVALID_ARG;
    }

    strncpy(session->peerIp, peerIp, sizeof(session->peerIp) - 1);
    session->peerIp[sizeof(session->peerIp) - 1] = '\0';

    session->peerPort = peerPort;
    session->hasPeer = true;

    return INET_OK;
}

/**
 * @brief Ferme le descripteur de socket et libère la session
 * @param session Session à détruire
 */
void session_destroy(session_t *session) {
    if (!session) {
        return;
    }
    if (session->fd >= 0) {
        close(session->fd);
        session->fd = -1;
    }
    free(session);
}