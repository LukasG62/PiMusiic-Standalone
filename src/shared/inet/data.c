/**
 * @file data.c
 * @brief Implémentation du transport de données réseau
 * @author Lukas Grando
 * @version 2.0
 */
#include "shared/inet/data.h"

#include <errno.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>

/**
 * @brief Envoie des octets bruts sur la session
 * @param session Session active
 * @param buffer Pointeur vers les octets à envoyer
 * @param size Nombre d'octets à envoyer
 * @return INET_OK en cas de succès, ou un code d'erreur négatif
 */
inet_err_t data_send(session_t *session, const void *buffer, size_t size) {
    if (!session || session->fd < 0 || (!buffer && size > 0)) {
        return INET_ERR_INVALID_ARG;
    }

    if (session->mode == SESSION_MODE_TCP) {
        if (size == 0) {
            return INET_OK;
        }

        size_t totalSent = 0;
        const uint8_t *ptr = (const uint8_t *)buffer;

        while (totalSent < size) {
            ssize_t bytesSent;
            do {
                bytesSent = send(session->fd, ptr + totalSent, size - totalSent, MSG_NOSIGNAL);
            } while (bytesSent < 0 && errno == EINTR);

            if (bytesSent < 0) {
                return INET_ERR_IO;
            }
            totalSent += (size_t)bytesSent;
        }

        return INET_OK;
    } else if (session->mode == SESSION_MODE_UDP) {
        if (!session->hasPeer) {
            return INET_ERR_INVALID_ARG;
        }
        if (size > DATA_UDP_MAX_PAYLOAD) {
            return INET_ERR_TOO_LARGE;
        }
        return data_sendto(session, buffer, size, session->peerIp, session->peerPort);
    }

    return INET_ERR_MODE;
}

/**
 * @brief Reçoit des octets bruts depuis la session (polymorphe TCP / UDP)
 * @param session Session active
 * @param buffer Tampon de destination pour les octets reçus (peut être NULL si size == 0)
 * @param size Nombre exact d'octets à lire en TCP, ou taille maximale du tampon en UDP
 * @param outReceived Pointeur optionnel recevant le nombre d'octets effectivement lus (peut être NULL)
 * @return INET_OK en cas de succès, INET_ERR_CLOSED sur EOF TCP, ou un code d'erreur négatif
 */
inet_err_t data_recv(session_t *session, void *buffer, size_t size, size_t *outReceived) {
    if (outReceived) {
        *outReceived = 0;
    }
    if (!session || session->fd < 0 || (!buffer && size > 0)) {
        return INET_ERR_INVALID_ARG;
    }

    if (session->mode == SESSION_MODE_TCP) {
        if (size == 0) {
            return INET_OK;
        }

        size_t totalReceived = 0;
        uint8_t *ptr = (uint8_t *)buffer;

        while (totalReceived < size) {
            ssize_t bytesRead;
            do {
                bytesRead = recv(session->fd, ptr + totalReceived, size - totalReceived, 0);
            } while (bytesRead < 0 && errno == EINTR);

            if (bytesRead == 0) {
                if (outReceived) {
                    *outReceived = totalReceived;
                }
                return INET_ERR_CLOSED;
            }
            if (bytesRead < 0) {
                if (outReceived) {
                    *outReceived = totalReceived;
                }
                return INET_ERR_IO;
            }

            totalReceived += (size_t)bytesRead;
        }

        if (outReceived) {
            *outReceived = totalReceived;
        }
        return INET_OK;
    } else if (session->mode == SESSION_MODE_UDP) {
        return data_recvfrom(session, buffer, size, outReceived, NULL, 0, NULL);
    }

    return INET_ERR_MODE;
}

/**
 * @brief Envoie un datagramme UDP vers une adresse IP et un port spécifiques
 * @param session Session en mode SESSION_MODE_UDP
 * @param buffer Pointeur vers le payload binaire à envoyer
 * @param size Taille du datagramme en octets (<= DATA_UDP_MAX_PAYLOAD)
 * @param destIp Adresse IPv4 du destinataire
 * @param destPort Port du destinataire
 * @return INET_OK en cas de succès, ou un code d'erreur négatif (inet_err_t)
 */
inet_err_t data_sendto(session_t *session, const void *buffer, size_t size, const char *destIp, uint16_t destPort) {
    if (!session || session->fd < 0 || !destIp || (!buffer && size > 0)) {
        return INET_ERR_INVALID_ARG;
    }
    if (session->mode != SESSION_MODE_UDP) {
        return INET_ERR_MODE;
    }
    if (size > DATA_UDP_MAX_PAYLOAD) {
        return INET_ERR_TOO_LARGE;
    }

    struct sockaddr_in destAddr;
    memset(&destAddr, 0, sizeof(destAddr));
    destAddr.sin_family = AF_INET;
    destAddr.sin_port = htons(destPort);

    if (inet_pton(AF_INET, destIp, &destAddr.sin_addr) <= 0) {
        return INET_ERR_INVALID_ARG;
    }

    uint8_t dummy = 0;
    const void *sendBuf = buffer ? buffer : (const void *)&dummy;
    ssize_t bytesSent;

    do {
        bytesSent = sendto(session->fd, sendBuf, size, 0,
                           (const struct sockaddr *)&destAddr, sizeof(destAddr));
    } while (bytesSent < 0 && errno == EINTR);

    if (bytesSent < 0 || (size_t)bytesSent != size) {
        return INET_ERR_IO;
    }

    if (session->peerIp != destIp) {
        strncpy(session->peerIp, destIp, sizeof(session->peerIp) - 1);
        session->peerIp[sizeof(session->peerIp) - 1] = '\0';
    }
    session->peerPort = destPort;
    session->hasPeer = true;

    return INET_OK;
}

/**
 * @brief Reçoit un datagramme UDP et récupère l'adresse et le port de l'émetteur
 * @param session Session en mode SESSION_MODE_UDP
 * @param buffer Tampon de réception du datagramme
 * @param maxSize Capacité maximale du tampon en octets
 * @param outReceived Pointeur optionnel recevant le nombre d'octets copiés (peut être NULL)
 * @param srcIpOut Tampon optionnel pour recevoir l'adresse IPv4 de l'émetteur (peut être NULL)
 * @param srcIpLen Taille du tampon srcIpOut
 * @param srcPortOut Pointeur optionnel recevant le port de l'émetteur (peut être NULL)
 * @return INET_OK en cas de succès, INET_ERR_TOO_LARGE si le datagramme a été tronqué, ou un code d'erreur
 */
inet_err_t data_recvfrom(session_t *session, void *buffer, size_t maxSize, size_t *outReceived,
                         char *srcIpOut, size_t srcIpLen, uint16_t *srcPortOut) {
    if (outReceived) {
        *outReceived = 0;
    }
    if (!session || session->fd < 0 || (!buffer && maxSize > 0)) {
        return INET_ERR_INVALID_ARG;
    }
    if (session->mode != SESSION_MODE_UDP) {
        return INET_ERR_MODE;
    }

    uint8_t dummy = 0;
    void *recvBuf = buffer ? buffer : (void *)&dummy;
    struct sockaddr_in srcAddr;
    socklen_t addrLen = sizeof(srcAddr);
    ssize_t bytesRead;

    do {
        memset(&srcAddr, 0, sizeof(srcAddr));
        addrLen = sizeof(srcAddr);
        bytesRead = recvfrom(session->fd, recvBuf, maxSize, MSG_TRUNC,
                             (struct sockaddr *)&srcAddr, &addrLen);
    } while (bytesRead < 0 && errno == EINTR);

    if (bytesRead < 0) {
        return INET_ERR_IO;
    }

    if (inet_ntop(AF_INET, &srcAddr.sin_addr, session->peerIp, sizeof(session->peerIp))) {
        session->peerPort = ntohs(srcAddr.sin_port);
        session->hasPeer = true;

        if (srcIpOut && srcIpLen > 0) {
            strncpy(srcIpOut, session->peerIp, srcIpLen - 1);
            srcIpOut[srcIpLen - 1] = '\0';
        }
        if (srcPortOut) {
            *srcPortOut = session->peerPort;
        }
    }

    if ((size_t)bytesRead > maxSize) {
        if (outReceived) {
            *outReceived = maxSize;
        }
        return INET_ERR_TOO_LARGE;
    }

    if (outReceived) {
        *outReceived = (size_t)bytesRead;
    }
    return INET_OK;
}