/**
 * @file session.h
 * @brief Gestion des sessions
 * @author Lukas Grando
 * @version 2.0
 */
#ifndef INET_SESSION_H
#define INET_SESSION_H

#include <arpa/inet.h>
#include <stdbool.h>
#include <stdint.h>
#include <sys/socket.h>

/**
 * @enum inet_err_t
 * @brief Codes d'erreurs unifiés pour la couche réseau
 */
typedef enum {
    INET_OK = 0,               /*!< Opération réussie */
    INET_ERR_INVALID_ARG = -1, /*!< Argument invalide (pointeur NULL, IP malformée, taille invalide) */
    INET_ERR_ALLOC = -2,       /*!< Échec d'allocation mémoire */
    INET_ERR_SOCKET = -3,      /*!< Échec de création ou de configuration de la socket */
    INET_ERR_BIND = -4,        /*!< Échec d'attachement (bind) à l'adresse ou au port */
    INET_ERR_LISTEN = -5,      /*!< Échec de mise en écoute TCP (listen) */
    INET_ERR_CONNECT = -6,     /*!< Échec de connexion au serveur distant */
    INET_ERR_ACCEPT = -7,      /*!< Échec d'acceptation d'une connexion cliente */
    INET_ERR_CLOSED = -8,      /*!< Connexion fermée proprement par le pair distant (EOF) */
    INET_ERR_IO = -9,          /*!< Erreur d'entrée/sortie réseau lors d'un envoi ou d'une réception */
    INET_ERR_MODE = -10,       /*!< Opération incompatible avec le mode de la session (TCP vs UDP) */
    INET_ERR_TOO_LARGE = -11   /*!< Message ou paquet dépassant la capacité maximale autorisée */
} inet_err_t;

/**
 * @enum session_mode_t
 * @brief Mode de transport de la session réseau
 */
typedef enum {
    SESSION_MODE_TCP = SOCK_STREAM, /*!< Mode TCP */
    SESSION_MODE_UDP = SOCK_DGRAM   /*!< Mode datagramme UDP */
} session_mode_t;

/**
 * @struct session_t
 * @brief Structure représentant une session de communication réseau (TCP ou UDP)
 * @note Allouée par les constructeurs `session_*`, à libérer par l'appelant via `session_destroy()`.
 */
typedef struct {
    int fd; /*!< Descripteur de fichier POSIX de la socket */
    session_mode_t mode; /*!< Mode de la socket (SESSION_MODE_TCP ou SESSION_MODE_UDP) */
    char localIp[INET_ADDRSTRLEN]; /*!< Adresse IPv4 locale sous forme textuelle */
    uint16_t localPort; /*!< Port local (en ordre d'octets hôte) */
    char peerIp[INET_ADDRSTRLEN]; /*!< Adresse IPv4 du pair distant (connecté en TCP ou cible/source en UDP) */
    uint16_t peerPort; /*!< Port du pair distant (en ordre d'octets hôte) */
    bool hasPeer; /*!< Vrai si peerIp et peerPort sont définis */
} session_t;

/**
 * @brief Convertit un code d'erreur réseau en chaîne descriptive constante
 * @param err Code d'erreur réseau à convertir
 * @return Chaîne de caractères constante décrivant l'erreur
 */
const char *inet_strerror(inet_err_t err);

/**
 * @brief Crée et démarre un serveur TCP en écoute
 * @param ipAddress Adresse IPv4 locale d'écoute
 * @param port Port local d'écoute
 * @param maxClients Taille maximale de la file d'attente de connexions
 * @param outServer Pointeur de sortie recevant la session serveur allouée
 * @return INET_OK en cas de succès, ou un code d'erreur négatif (inet_err_t)
 */
inet_err_t session_listen(const char *ipAddress, uint16_t port, int maxClients, session_t **outServer);

/**
 * @brief Accepte une connexion entrante sur un serveur TCP en écoute
 * @param server Session serveur TCP en écoute
 * @param outClient Pointeur de sortie recevant la session cliente allouée
 * @return INET_OK en cas de succès, ou un code d'erreur négatif (inet_err_t)
 */
inet_err_t session_accept(session_t *server, session_t **outClient);

/**
 * @brief Établit une connexion TCP vers un serveur distant
 * @param ipAddress Adresse IPv4 du serveur distant
 * @param port Port du serveur distant
 * @param outClient Pointeur de sortie recevant la session cliente allouée
 * @return INET_OK en cas de succès, ou un code d'erreur négatif (inet_err_t)
 */
inet_err_t session_connect(const char *ipAddress, uint16_t port, session_t **outClient);

/**
 * @brief Crée une session UDP, optionnellement attachée (bind) à une adresse/port local
 * @param bindIp Adresse IPv4 locale à laquelle attacher la socket
 * @param bindPort Port local d'attachement
 * @param outSession Pointeur de sortie recevant la session UDP allouée
 * @return INET_OK en cas de succès, ou un code d'erreur négatif (inet_err_t)
 */
inet_err_t session_create_udp(const char *bindIp, uint16_t bindPort, session_t **outSession);

/**
 * @brief Définit ou met à jour le pair distant par défaut d'une session
 * @param session Session réseau à mettre à jour
 * @param peerIp Adresse IPv4 du pair distant
 * @param peerPort Port du pair distant
 * @return INET_OK en cas de succès, ou INET_ERR_INVALID_ARG si les paramètres sont invalides
 */
inet_err_t session_set_peer(session_t *session, const char *peerIp, uint16_t peerPort);

/**
 * @brief Ferme le descripteur de socket et libère la session allouée
 * @param session Session à détruire
 */
void session_destroy(session_t *session);

#endif /* INET_SESSION_H */