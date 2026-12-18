/**
  \file   socket.c
  \author Aleksey Lekhtin
  \date   Feb 28, 2005
  \brief  Socket operations
*/

#include <errno.h>
#include <fcntl.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "dbg.h"
#include "log.h"
#include "socket.h"
///// #include "wsa.h"

//-----------------------------------------------------------
const char *socket_strerror(const int err)
{
#ifdef __linux__
    if (err == 0) {
        return "no error";
    }
    return strerror(err);
#endif
}

//---------------------------------------------------------
int set_socket_errno(socket_t *sock)
{
#ifdef __linux__
    sock->err = errno;
#endif
#ifdef _WIN32
    sock->err = WSAGetLastError();
#endif
    return sock->err;
}

//-----------------------------------------------------------
void socket_set_nonblocking(const int fd)
{
    const int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        fcntl(fd, F_SETFL, (int)((unsigned int)flags | (unsigned int)O_NONBLOCK));
    }
}

//-----------------------------------------------------------
void socket_set_tcp_options(const int fd)
{
    const int optval = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&optval, sizeof(optval));
    setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &optval, sizeof(optval));

    const int keepidle = 10;
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &keepidle, sizeof(keepidle));

    const int keepintvl = 3;
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &keepintvl, sizeof(keepintvl));

    const int keepcnt = 3;
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &keepcnt, sizeof(keepcnt));

    const int nodelay = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
}

//-----------------------------------------------------------
static bool set_socket_opts(socket_t *sock)
{
    const int enable = 1;
    socklen_t optlen = sizeof(enable);
    int ret = setsockopt(sock->fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&enable, optlen);
    if (ret < 0) {
        set_socket_errno(sock);
        LOG(ERROR, "%d - setsockopt(SO_REUSEADDR) error (%s)\n", sock->fd, socket_strerror(sock->err));
        DBG_ERROR("ERROR: %d - setsockopt(SO_REUSEADDR) error (%s)\n", sock->fd, socket_strerror(sock->err));
        return false;
    }

    const int keepalive = 0;
    optlen = sizeof(keepalive);
    ret = setsockopt(sock->fd, SOL_SOCKET, SO_KEEPALIVE, (const char *)&keepalive, optlen);
    if (ret < 0) {
        set_socket_errno(sock);
        DBG_ERROR("ERROR: %d - setsockopt(SO_KEEPALIVE) error (%s)\n", sock->fd, socket_strerror(sock->err));
        return false;
    }

    const int dontroute = 1;
    optlen = sizeof(dontroute);
    ret = setsockopt(sock->fd, SOL_SOCKET, SO_DONTROUTE, (const char *)&dontroute, optlen);
    if (ret < 0) {
        set_socket_errno(sock);
        LOG(ERROR, "%d - setsockopt(SO_DONTROUTE) error (%s)\n", sock->fd, socket_strerror(sock->err));
        DBG_ERROR("ERROR: %d - setsockopt(SO_DONTROUTE) error (%s)\n", sock->fd, socket_strerror(sock->err));
        return false;
    }
    return true;
}

//-----------------------------------------------------------
bool socket_open(socket_t *sock, int type, int proto)
{
    socket_close_fd(&sock->fd);

    sock->fd = socket(AF_INET, type, proto);
    if (sock->fd == INVALID_SOCKET || sock->fd == 0) {
        set_socket_errno(sock);
        LOG(ERROR, "%s - %s\n", sock->name, socket_strerror(sock->err));
        DBG_ERROR("\nERROR: %s - %s\n", sock->name, socket_strerror(sock->err));
        return false;
    }
    sock->type = type;

    if (!set_socket_opts(sock)) {
        return false;
    }

    sock->sockaddrin.sin_family = AF_INET;
    sock->sockaddrin.sin_port = htons(sock->port);
    sock->sockaddrin.sin_addr.s_addr = INADDR_ANY;

    if (type == SOCK_DGRAM) {
        if (!sock->ip || sock->ip[0] == 0 || strcasecmp(sock->ip, "0.0.0.0") == 0) {
            DBG_ERROR("\nERROR: invalid ip address '%s'\n", sock->ip);
            socket_close_fd(&sock->fd);
            return false;
        }

        if (bind(sock->fd, (struct sockaddr *)&sock->sockaddrin, sizeof(sock->sockaddrin)) < 0) {
            set_socket_errno(sock);
            LOG(ERROR, "[tid:%08lX] %s - bind failed: %s (port: %d)\n", pthread_self(), sock->name,
                socket_strerror(sock->err), sock->port);
            DBG_ERROR("[tid:%08lX] %s - bind failed: %s (port: %d)\n", pthread_self(), sock->name,
                      socket_strerror(sock->err), sock->port);
            socket_close_fd(&sock->fd);
            return false;
        }

        int rc = inet_pton(AF_INET, sock->ip, &sock->sockaddrin.sin_addr);
        if (rc != 1) {
            set_socket_errno(sock);
            LOG(ERROR, "invalid IPv4 network address: %s (%s)\n", sock->ip, socket_strerror(sock->err));
            DBG_ERROR("\nERROR: invalid IPv4 network address: %s (%s)\n", sock->ip, socket_strerror(sock->err));
            socket_close_fd(&sock->fd);
            return false;
        }
    }

    return true;
}

//-----------------------------------------------------------
void socket_close_fd(SOCKET *fd)
{
    if (fd && *fd != INVALID_SOCKET) {
        if (*fd == 0 || *fd == 1 || *fd == 2) {
            return;
        }
        int ret = shutdown(*fd, SHUT_RDWR);
        if (ret == -1) {
            int e = errno;
            if (e != ENOTCONN) {
                LOG(ERROR, "socket shutdown(%d) error %s (%d)\n", *fd, strerror(e), e);
            }
        }
        ret = closesocket(*fd);
        if (ret == -1) {
            int e = errno;
            LOG(ERROR, "socket close(%d) error %s (%d)\n", *fd, strerror(e), e);
        }
        *fd = INVALID_SOCKET;
    }
}

//-----------------------------------------------------------
bool socket_bind(socket_t *sock)
{
    const char *s = inet_ntoa(sock->sockaddrin.sin_addr);
    int ret = bind(sock->fd, (SOCKADDR *)&sock->sockaddrin, sizeof(SOCKADDR));
    if (ret == SOCKET_ERROR) {
        set_socket_errno(sock);
        LOG(ERROR, "%s: %s:%d - %s\n", sock->name, (s ? s : "?.?.?.?"), sock->port, socket_strerror(sock->err));
        return false;
    }
    return true;
}

//-----------------------------------------------------------
bool socket_listen(socket_t *sock)
{
    int ret = listen(sock->fd, 20);
    if (ret == SOCKET_ERROR) {
        set_socket_errno(sock);
        LOG(ERROR, "%s %s\n", sock->name, socket_strerror(sock->err));
        return false;
    }
    return true;
}

//-----------------------------------------------------------
int socket_accept(socket_t *sock)
{
    socklen_t fromlen = sizeof(SOCKADDR);
    int fd = accept(sock->fd, (SOCKADDR *)&sock->sockaddrin, &fromlen);
    if (fd == INVALID_SOCKET || fd == 0) {
        set_socket_errno(sock);
        return INVALID_SOCKET;
    }
    const char *s = inet_ntoa(sock->sockaddrin.sin_addr);
    strncpy(sock->cli_ip, (s ? s : "-.-.-.-"), sizeof(sock->cli_ip) - 1);
    sock->cli_host[0] = 0;
    getnameinfo((SOCKADDR *)&sock->sockaddrin, sizeof(SOCKADDR_IN), sock->cli_host, NI_MAXHOST, NULL, 0, 0);
    return fd;
}

//-----------------------------------------------------------
int socket_recv(socket_t *sock, char *buf, int buflen)
{
    int nread = (int)recv(sock->fd, buf, buflen, 0);
    if (nread == -1) {
        set_socket_errno(sock);
        return -1;
    }
    if (nread == 0) {
        set_socket_errno(sock);
        return 0;
    }
    return nread;
}

//-----------------------------------------------------------
int socket_send(socket_t *sock, const char *data, const size_t datalen)
{
    if (!data || datalen == 0) {
        sock->err = EINVAL;
        return -1;
    }
    if (sock->fd == INVALID_SOCKET || sock->fd == 0) {
        sock->err = EINVAL;
        return -1;
    }

    int sent_bytes = 0;
    int ret = 0;
    size_t len = datalen;
    const char *p = data;
    do {
        p += ret;
        len -= ret;
        if (sock->type == SOCK_DGRAM) {
            ret = sendto(sock->fd, p, len, MSG_NOSIGNAL, (SOCKADDR *)&sock->sockaddrin, sizeof(sock->sockaddrin));
        } else if (sock->type == SOCK_STREAM) {
            ret = send(sock->fd, p, len, MSG_NOSIGNAL);
        } else {
            sock->err = EINVAL;
            return -1;
        }
        if (ret == SOCKET_ERROR) {
            set_socket_errno(sock);
            return -1;
        }
        sent_bytes += ret;
    } while ((size_t)ret != len);

    return sent_bytes;
}

//-----------------------------------------------------------
const char *socket_type(int type)
{
    if (type == SOCK_STREAM) return "SOCK_STREAM";
    if (type == SOCK_DGRAM)  return "SOCK_DGRAM";
    return "UNKN";
}

//-----------------------------------------------------------
const char *socket_proto(int proto)
{
    if (proto == IPPROTO_IP)   return "IPPROTO_IP";
    if (proto == IPPROTO_IPV6) return "IPPROTO_IPV6";
    if (proto == IPPROTO_UDP)  return "IPPROTO_UDP";
    return "UNKN";
}
