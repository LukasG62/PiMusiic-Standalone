/**
 * @file data.h
 * @brief Transport de données réseau
 * @author Lukas Grando
 * @version 2.0
 */
#ifndef INET_DATA_H
#define INET_DATA_H

#include "shared/inet/session.h"
#include <stddef.h>
#include <stdint.h>

/** @brief Taille maximale d'un paquet binaire */
#define DATA_MAX_PACKET_SIZE 262144U

/** @brief Taille maximale d'un datagramme UDP */
#define DATA_UDP_MAX_PAYLOAD 65507U

/**
 * @brief Envoie des octets bruts sur la session
 * @param session Session active
 * @param buffer Pointeur vers les octets à envoyer
 * @param size Nombre d'octets à envoyer
 * @return INET_OK en cas de succès, ou un code d'erreur négatif
 * @warning le tampon `buffer` doit rester valide jusqu'à la fin de l'appel
 * @see inet_err_t, session_t
 */
inet_err_t data_send(session_t *session, const void *buffer, size_t size);

/**
 * @brief Reçoit des octets bruts depuis la session
 * @param session Session active
 * @param buffer Tampon de destination pour les octets reçus
 * @param size Nombre exact d'octets à lire en TCP, ou capacité maximale du tampon en UDP
 * @param outReceived Pointeur optionnel recevant le nombre d'octets effectivement lus
 * @return INET_OK en cas de succès, INET_ERR_CLOSED sur EOF TCP, ou un code d'erreur négatif
 */
inet_err_t data_recv(session_t *session, void *buffer, size_t size, size_t *outReceived);

/**
 * @brief Envoie un datagramme UDP vers une adresse IP et un port spécifiques
 * @param session Session en mode SESSION_MODE_UDP
 * @param buffer Pointeur vers le payload binaire à envoyer
 * @param size Taille du datagramme en octets
 * @param destIp Adresse IPv4 du destinataire
 * @param destPort Port du destinataire
 * @return INET_OK en cas de succès, ou un code d'erreur négatif (inet_err_t)
 */
inet_err_t data_sendto(session_t *session, const void *buffer, size_t size, const char *destIp, uint16_t destPort);

/**
 * @brief Reçoit un datagramme UDP et récupère l'adresse et le port de l'émetteur
 * @param session Session en mode SESSION_MODE_UDP
 * @param buffer Tampon de réception du datagramme
 * @param maxSize Capacité maximale du tampon en octets
 * @param outReceived Pointeur optionnel recevant le nombre d'octets copiés
 * @param srcIpOut Tampon optionnel pour recevoir l'adresse IPv4 de l'émetteur
 * @param srcIpLen Taille du tampon srcIpOut
 * @param srcPortOut Pointeur optionnel recevant le port de l'émetteur
 * @return INET_OK en cas de succès, INET_ERR_TOO_LARGE si le datagramme a été tronqué, ou un code d'erreur
 */
inet_err_t data_recvfrom(session_t *session, void *buffer, size_t maxSize, size_t *outReceived, char *srcIpOut, size_t srcIpLen, uint16_t *srcPortOut);


#endif /* INET_DATA_H */