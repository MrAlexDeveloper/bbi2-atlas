/**
  \file   wits.c
  \brief  WITS TCP-сервер на базе неблокирующего epoll
*/

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "cfg.h"
#include "dbg.h"
#include "log.h"
#include "socket.h"
#include "utils.h"
#include "wits.h"

#include <threads.h>

#include "epol.h"

static wits_t m_wits = {
        .name = "WITS",
        .fd = -1,
        .listen_fd = -1,
        .clients = NULL,
        .total_clients = 0,
        .packet.nmem = 0,
        .packet.bytes = NULL,
        .packet.nbytes = 0,
        .record_id = 1,
        .logical_record_type = 151,
        .config = {
                .fname = "wits.cfg",
                .host = {0},
                .port = 0,
        },
};

//---------------------------------------------------------
wits_t *wits(void)
{
    return &m_wits;
}

//---------------------------------------------------------
static int compare_rec(const void *a, const void *b)
{
    const wits_cfg_rec_t *r1 = (const wits_cfg_rec_t *) a;
    const wits_cfg_rec_t *r2 = (const wits_cfg_rec_t *) b;
    return (r1->code > r2->code) - (r1->code < r2->code);
}

//---------------------------------------------------------
static bool wits_create_default_config(const char *fname)
{
    const time_t tim = time(NULL);
    FILE *fp = fopen(fname, "w");
    if (!fp) {
        return false;
    }

    char buf[4 * 1024] = {0};
    snprintf(buf, sizeof(buf) - 1,
             "# Created: %s"
             "#\n"
             "port=0\n\n"
             "rec01=The_Well\n"
             "rec03=151\n"
             "pressure1=21\n"
             "pressure2=41\n"
             "hookload=14\n"
             "encoder1=12\n"
             "encoder2=42\n\n",
             ctime(&tim));
    const size_t nwrote = fwrite(buf, strlen(buf), 1, fp);
    fclose(fp);
    return (nwrote == 1);
}

//---------------------------------------------------------
static void wits_read_config(void)
{
    m_wits.config.nrecs = 0;

    char fname[1024];
    snprintf(fname, sizeof(fname), "%s/%s", cfg()->appdir, m_wits.config.fname);
    int fd = open(fname, O_RDONLY, 0640);
    if (fd == -1) {
        if (errno != ENOENT) {
            LOG(ERROR, "Can't open WITS config '%s' (%s)\n", fname, strerror(errno));
            return;
        }
        wits_create_default_config(fname);
        fd = open(fname, O_RDONLY, 0640);
        if (fd == -1) {
            return;
        }
    }

    char text[2048] = {0};
    const ssize_t nread = read(fd, text, sizeof(text) - 1);
    close(fd);
    if (nread <= 0) {
        return;
    }

    char *p0 = text;
    const char *pend = text + nread;
    do {
        char *p1 = p0;
        char *p2 = p0;

        while (*p2 != '\n' && *p2 != '\0') {
            p2++;
        }
        *p2 = '\0';
        p0 = p2 + 1;

        char *p = strchr(p1, '#');
        if (p) {
            *p = '\0';
        }

        p = strchr(p1, '=');
        if (!p) {
            continue;
        }
        *p = '\0';
        p++;

        alltrim(p1);
        alltrim(p);

        wits_cfg_rec_t *rec = &m_wits.config.recs[m_wits.config.nrecs];
        rec->item = WITS_REC_NONE;

        if (strcasecmp(p1, "port") == 0 || strcasecmp(p1, "wits_port") == 0) {
            m_wits.config.port = (uint16_t) strtol(p, NULL, 10);
        } else if (strcasecmp(p1, "rec01") == 0) {
            rec->item = WITS_WELL_ID;
            rec->code = 1;
            strncpy(rec->text, p, sizeof(rec->text) - 1);
        } else if (strcasecmp(p1, "rec03") == 0) {
            rec->item = WITS_REC_TYPE;
            rec->code = 3;
            strncpy(rec->text, p, sizeof(rec->text) - 1);
        } else {
            const int code = (int) strtol(p, NULL, 10);
            if (code > 0) {
                if (strcasecmp(p1, "pressure1") == 0) {
                    rec->item = WITS_REC_PS1;
                } else if (strcasecmp(p1, "pressure2") == 0) {
                    rec->item = WITS_REC_PS2;
                } else if (strcasecmp(p1, "hookload") == 0) {
                    rec->item = WITS_REC_HKLD;
                } else if (strcasecmp(p1, "encoder1") == 0) {
                    rec->item = WITS_REC_ENC1;
                } else if (strcasecmp(p1, "encoder2") == 0) {
                    rec->item = WITS_REC_ENC2;
                }
            }
            if (rec->item != WITS_REC_NONE) {
                rec->code = code;
            }
        }

        if (rec->item != WITS_REC_NONE && m_wits.config.nrecs < 32) {
            m_wits.config.nrecs++;
        }
    } while (p0 < pend);

    qsort(m_wits.config.recs, (size_t) m_wits.config.nrecs, sizeof(m_wits.config.recs[0]), compare_rec);
}

//---------------------------------------------------------
static void wits_remove_client(wits_client_t *cli)
{
    if (!cli) {
        return;
    }
    mtx_lock(&m_wits.clients_mutex);
    if (cli->prev) {
        cli->prev->next = cli->next;
    }
    if (cli->next) {
        cli->next->prev = cli->prev;
    }
    if (m_wits.clients == cli) {
        m_wits.clients = cli->next;
    }
    m_wits.total_clients--;
    mtx_unlock(&m_wits.clients_mutex);

    if (cli->fd >= 0) {
        epoll_ctl(epoll_fd(), EPOLL_CTL_DEL, cli->fd, NULL);
    }
    if (cli->fd >= 0) {
        DBG_DEBUG("WITS client disconnected (fd:%d)\n", cli->fd);
        close(cli->fd);
    }
    free(cli);
}

//---------------------------------------------------------
static bool wits_flush_tx(wits_client_t *cli)
{
    while (cli->tx_beg < cli->tx_len) {
        const size_t to_send = cli->tx_len - cli->tx_beg;
        const ssize_t sent = send(cli->fd, cli->tx_buf + cli->tx_beg, to_send, MSG_NOSIGNAL);
        if (sent < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                struct epoll_event ev = {
                        .events = EPOLLIN | EPOLLOUT | EPOLLET | EPOLLRDHUP,
                        .data.ptr = cli,
                };
                epoll_ctl(epoll_fd(), EPOLL_CTL_MOD, cli->fd, &ev);
                return true;
            }
            if (errno == EINTR) {
                continue;
            }
            m_wits.send_error++;
            LOG(ERROR, "WITS send failed (fd:%d): %s\n", cli->fd, strerror(errno));
            return false;
        }
        cli->tx_beg += (size_t) sent;
        m_wits.send_ok++;
    }

    cli->tx_len = 0;
    cli->tx_beg = 0;

    struct epoll_event ev = {
            .events = EPOLLIN | EPOLLET | EPOLLRDHUP,
            .data.ptr = cli,
    };
    epoll_ctl(epoll_fd(), EPOLL_CTL_MOD, cli->fd, &ev);
    return true;
}

//---------------------------------------------------------
static void on_wits_client_event(const struct epoll_event *event, void *arg)
{
    (void) arg;
    wits_client_t *cli = event->data.ptr;

    if (event->events & EPOLLIN) {
        char discard[256];
        while (true) {
            const ssize_t n = recv(cli->fd, discard, sizeof(discard), 0);
            if (n < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    break;
                }
                if (errno == EINTR) {
                    continue;
                }
                wits_remove_client(cli);
                return;
            }
            if (n == 0) {
                wits_remove_client(cli);
                return;
            }
        }
    }

    if (event->events & (EPOLLERR | EPOLLHUP | EPOLLRDHUP)) {
        wits_remove_client(cli);
        return;
    }

    if (event->events & EPOLLOUT) {
        if (!wits_flush_tx(cli)) {
            wits_remove_client(cli);
        }
    }
}

//---------------------------------------------------------
static void on_wits_accept_event(const struct epoll_event *event, void *arg)
{
    (void) event;
    (void) arg;

    while (true) {
        struct sockaddr_in cli_addr;
        socklen_t cli_len = sizeof(cli_addr);

        mtx_lock(&m_wits.clients_mutex);
        const int total_clients = m_wits.total_clients;
        mtx_unlock(&m_wits.clients_mutex);
        if (total_clients >= WITS_MAX_CLIENTS) {
            const int drop_sock = accept(m_wits.listen_fd, NULL, NULL);
            if (drop_sock == -1) {
                break;
            }
            close(drop_sock);
            continue;
        }

        const int cli_fd = accept(m_wits.listen_fd, (struct sockaddr *) &cli_addr, &cli_len);
        if (cli_fd == -1) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
            }
            if (errno == EINTR || errno == ECONNABORTED) {
                continue;
            }
            LOG(ERROR, "WITS accept error: %s\n", strerror(errno));
            break;
        }

        socket_set_nonblocking(cli_fd);
        socket_set_tcp_options(cli_fd);

        wits_client_t *cli = calloc(1, sizeof(wits_client_t));
        if (!cli) {
            close(cli_fd);
            continue;
        }

        cli->fd = cli_fd;
        cli->epol.on_event = on_wits_client_event;

        if (epoll_fd() >= 0) {
            struct epoll_event ev = {
                    .events = EPOLLIN | EPOLLET | EPOLLRDHUP,
                    .data.ptr = cli,
            };
            if (epoll_ctl(epoll_fd(), EPOLL_CTL_ADD, cli_fd, &ev) < 0) {
                LOG(ERROR, "[%s] epoll_ctl(%d, EPOLL_CTL_ADD, cli_fd:%d) failed (%s)\n",
                          m_wits.name, epoll_fd(), cli_fd, strerror(errno));
                close(cli_fd);
                free(cli);
                continue;
            }
        }

        mtx_lock(&m_wits.clients_mutex);
        cli->next = m_wits.clients;
        if (m_wits.clients) {
            m_wits.clients->prev = cli;
        }
        m_wits.clients = cli;
        m_wits.total_clients++;
        mtx_unlock(&m_wits.clients_mutex);

        DBG_DEBUG("WITS client connected from %s (fd:%d)\n", inet_ntoa(cli_addr.sin_addr), cli_fd);
    }
}

//---------------------------------------------------------
void wits_send_data(void)
{
    if (m_wits.config.port == 0 || !m_wits.clients) {
        return;
    }

    wits_create_packet();
    if (!m_wits.packet.bytes || m_wits.packet.nbytes <= 0) {
        return;
    }

    const size_t pkt_len = (size_t) m_wits.packet.nbytes;
    wits_client_t *curr = m_wits.clients;
    while (curr) {
        wits_client_t *next = curr->next;

        if (curr->tx_beg > 0) {
            const size_t rem = curr->tx_len - curr->tx_beg;
            memmove(curr->tx_buf, curr->tx_buf + curr->tx_beg, rem);
            curr->tx_len = rem;
            curr->tx_beg = 0;
        }
        if (pkt_len > sizeof(curr->tx_buf) - curr->tx_len) {
            LOG(ERROR, "WITS client tx buffer full, dropping slow client (fd:%d)\n", curr->fd);
            wits_remove_client(curr);
            curr = next;
            continue;
        }
        memcpy(curr->tx_buf + curr->tx_len, m_wits.packet.bytes, pkt_len);
        curr->tx_len += pkt_len;
        if (!wits_flush_tx(curr)) {
            wits_remove_client(curr);
        }
        curr = next;
    }
}

//---------------------------------------------------------
bool wits_epoll_deregistration(void)
{
    if (m_wits.listen_fd >= 0) {
        if (epoll_fd() >= 0) {
            epoll_ctl(epoll_fd(), EPOLL_CTL_DEL, m_wits.listen_fd, NULL);
        }
        if (m_wits.listen_fd >= 0) {
            close(m_wits.listen_fd);
            m_wits.listen_fd = -1;
        }
    }
    return true;
}

//---------------------------------------------------------
bool wits_epoll_registration(void)
{
    if (m_wits.fd < 0) {
        return true;
    }
    if (epoll_fd() >= 0) {
        struct epoll_event ev = {
                .events = EPOLLIN | EPOLLET,
                .data.ptr = &m_wits,
        };
        if (epoll_ctl(epoll_fd(), EPOLL_CTL_ADD, m_wits.fd, &ev) < 0) {
            LOG(ERROR, "[%s] epoll_ctl(%d, EPOLL_CTL_ADD, fd:%-2d) failed. (%s)\n",
                m_wits.name, epoll_fd(), m_wits.fd, strerror(errno));
            return false;
        }
        m_wits.epol.on_event = on_wits_accept_event;
    }
    return true;
}

//---------------------------------------------------------
void wits_close(void)
{
    mtx_lock(&m_wits.clients_mutex);
    while (m_wits.clients) {
        wits_remove_client(m_wits.clients);
    }
    wits_packet_free();
    mtx_unlock(&m_wits.clients_mutex);
}

//---------------------------------------------------------
bool wits_init(void)
{
    wits_read_config();
    if (m_wits.config.port == 0) {
        const char *msg = "Wits port is zero - not started";
        LOG(INFO, "%s\n", msg);
        DBG_INFO("%s\n", msg);
        return true;
    }
    wits_packet_init();
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        const char *msg = "WITS socket() failed:";
        LOG(ERROR, "%s %s\n", msg, strerror(errno));
        return false;
    }
    const int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    socket_set_nonblocking(fd);
    struct sockaddr_in addr = {
            .sin_family = AF_INET,
            .sin_port = htons(m_wits.config.port),
            .sin_addr.s_addr = INADDR_ANY,
    };
    if (bind(fd, (struct sockaddr *) &addr, sizeof(addr)) < 0) {
        const char *msg = "WITS binding failed:";
        LOG(ERROR, "%s port:%d (%s)\n", msg, m_wits.config.port, strerror(errno));
        close(fd);
        return false;
    }
    if (listen(fd, SOMAXCONN) < 0) {
        const char *msg = "WITS listening failed:";
        LOG(ERROR, "%s (%s)\n", msg, strerror(errno));
        close(fd);
        return false;
    }
    m_wits.listen_fd = fd;
    mtx_init(&m_wits.clients_mutex, mtx_plain);

    const char *msg = "WITS server started on port";
    LOG(INFO, "%s %u\n", msg, m_wits.config.port);
    DBG_INFO("%s %u\n", msg, m_wits.config.port);
    return true;
}
