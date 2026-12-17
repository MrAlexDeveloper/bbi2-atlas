/**
  \file   cmd.c
  \brief  The ESZ7 command server (non-blocking epoll)
*/

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "cfg.h"
#include "cmd_pkt.h"
#include "core.h"
#include "dbg.h"
#include "epoll_t.h"
#include "log.h"
#include "socket.h"

#define CMD_MAX_CLIENTS 16
#define CMD_BUF_SIZE    (MAX_PCKT_SIZE * 2)

typedef struct cmd_client_t
{
    epoll_source_t epol;
    int fd;
    int epoll_fd;
    struct cmd_client_t *next;
    struct cmd_client_t *prev;

    char rx_buf[CMD_BUF_SIZE];
    size_t rx_len;

    char tx_buf[CMD_BUF_SIZE];
    size_t tx_len;
    size_t tx_beg;
} cmd_client_t;

typedef struct cmd_srv_t
{
    epoll_source_t epol;
    int listen_fd;
    int epoll_fd;
    int port;
    cmd_client_t *clients;
    int total_clients;
} cmd_srv_t;

static cmd_srv_t m_cmd_srv = {
        .listen_fd = -1,
        .epoll_fd = -1,
        .port = DEF_CMD_PORT,
        .clients = NULL,
        .total_clients = 0,
};

//---------------------------------------------------------
static void cmd_remove_client(cmd_client_t *cli)
{
    if (!cli) {
        return;
    }
    if (cli->prev) {
        cli->prev->next = cli->next;
    }
    if (cli->next) {
        cli->next->prev = cli->prev;
    }
    if (m_cmd_srv.clients == cli) {
        m_cmd_srv.clients = cli->next;
    }
    m_cmd_srv.total_clients--;

    if (cli->epoll_fd >= 0 && cli->fd >= 0) {
        epoll_ctl(cli->epoll_fd, EPOLL_CTL_DEL, cli->fd, NULL);
    }
    if (cli->fd >= 0) {
        DBG_DEBUG("cmd client disconnected (fd:%d)\n", cli->fd);
        close(cli->fd);
    }
    free(cli);
}

//---------------------------------------------------------
static bool cmd_flush_tx(cmd_client_t *cli)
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
                epoll_ctl(cli->epoll_fd, EPOLL_CTL_MOD, cli->fd, &ev);
                return true;
            }
            if (errno == EINTR) {
                continue;
            }
            DBG_ERROR("cmd send error (fd:%d): %s\n", cli->fd, strerror(errno));
            return false;
        }
        cli->tx_beg += (size_t) sent;
    }

    cli->tx_len = 0;
    cli->tx_beg = 0;

    struct epoll_event ev = {
            .events = EPOLLIN | EPOLLET | EPOLLRDHUP,
            .data.ptr = cli,
    };
    epoll_ctl(cli->epoll_fd, EPOLL_CTL_MOD, cli->fd, &ev);
    return true;
}

//---------------------------------------------------------
static bool cmd_queue_response(cmd_client_t *cli, cmd_pkt_t *resp)
{
    if (!resp) {
        return true;
    }

    const size_t pkt_sz = resp->header.pckt_size;
    cmd_pkt_hton(resp);

    if (cli->tx_beg > 0) {
        const size_t rem = cli->tx_len - cli->tx_beg;
        memmove(cli->tx_buf, cli->tx_buf + cli->tx_beg, rem);
        cli->tx_len = rem;
        cli->tx_beg = 0;
    }

    if (pkt_sz > sizeof(cli->tx_buf) - cli->tx_len) {
        LOG(ERROR, "cmd tx buffer overflow (fd:%d)\n", cli->fd);
        free(resp);
        return false;
    }

    memcpy(cli->tx_buf + cli->tx_len, resp, pkt_sz);
    cli->tx_len += pkt_sz;
    free(resp);

    return cmd_flush_tx(cli);
}

//---------------------------------------------------------
static cmd_pkt_t *command_processing(const char *bytes, size_t nbytes)
{
    char errmsg[256] = {0};
    cmd_pkt_t *packet = (cmd_pkt_t *) bytes;
    cmd_pkt_dbg_print(packet);

    if (!cmd_pkt_check(bytes, nbytes, errmsg, sizeof(errmsg))) {
        LOG(INFO, "invalid cmd packet ignored: %s\n", errmsg);
        DBG_ERROR("invalid cmd packet ignored: %s\n", errmsg);
        const char *msg = "Invalid packet";
        cmd_pkt_t *resp = cmd_pkt_make_cmd(CMD_NONE, msg, strlen(msg));
        resp->header.errcode = PKT_WRONG;
        return resp;
    }

    if (packet->cmd == CMD_PING) {
        return cmd_pkt_make_cmd(CMD_PONG, NULL, 0);
    }

    if (packet->cmd == CMD_GET_DPT_DELAY) {
        cmd_pkt_t *resp = cmd_pkt_make_cmd(packet->cmd, NULL, 0);
        resp->value = (uint64_t) cfg()->dpt_delay;
        return resp;
    }

    if (packet->cmd == CMD_SET_DPT_DELAY) {
        const uint32_t value = (uint32_t) packet->value;
        cmd_pkt_t *resp = cmd_pkt_make_cmd(packet->cmd, NULL, 0);
        if (value > 50) {
            resp->header.errcode = PKT_WRONG;
        } else {
            cfg()->dpt_delay = (int) value;
            cfg_save_work_status();
        }
        return resp;
    }

    if (packet->cmd == CMD_GET_CH_SWAP) {
        cmd_pkt_t *resp = cmd_pkt_make_cmd(packet->cmd, NULL, 0);
        resp->value = cfg()->swap_channels12 ? 1 : 0;
        return resp;
    }

    if (packet->cmd == CMD_SET_CH_SWAP) {
        const int value = (int) packet->value;
        cmd_pkt_t *resp = cmd_pkt_make_cmd(packet->cmd, NULL, 0);
        cfg()->swap_channels12 = (value == 1);
        cfg_save_work_status();
        return resp;
    }

    LOG(INFO, "command 0x%02X ignored\n", packet->cmd);
    const char *msg = "Unknown command";
    cmd_pkt_t *resp = cmd_pkt_make_cmd(CMD_NONE, msg, strlen(msg));
    resp->header.errcode = PKT_WRONG;
    return resp;
}

//---------------------------------------------------------
static bool cmd_process_rx_stream(cmd_client_t *cli)
{
    const size_t fix_sz = sizeof(cmd_pkt_t);
    size_t offset = 0;

    while (cli->rx_len - offset >= fix_sz) {
        cmd_pkt_t pkt_copy;
        memcpy(&pkt_copy, cli->rx_buf + offset, fix_sz);
        cmd_pkt_ntoh(&pkt_copy);

        if (memcmp(pkt_copy.header.sign, PKT_SIGN, sizeof(PKT_SIGN)) != 0 ||
            pkt_copy.header.hdr_size != sizeof(cmd_pkt_hdr_t)) {
            LOG(ERROR, "BAD CMD PACKET signature/header from fd:%d\n", cli->fd);
            return false;
        }

        const size_t total_pkt_sz = fix_sz + (size_t) pkt_copy.header.data_len;
        if (total_pkt_sz > MAX_PCKT_SIZE) {
            LOG(ERROR, "CMD PACKET too large (%zu > %d) from fd:%d\n", total_pkt_sz, MAX_PCKT_SIZE, cli->fd);
            return false;
        }

        if (cli->rx_len - offset < total_pkt_sz) {
            break;
        }

        char *raw_pkt = cli->rx_buf + offset;
        cmd_pkt_ntoh((cmd_pkt_t *) raw_pkt);

        cmd_pkt_t *resp = command_processing(raw_pkt, total_pkt_sz);
        if (!cmd_queue_response(cli, resp)) {
            return false;
        }

        offset += total_pkt_sz;
    }

    const size_t rem = cli->rx_len - offset;
    if (rem > 0 && offset > 0) {
        memmove(cli->rx_buf, cli->rx_buf + offset, rem);
    }
    cli->rx_len = rem;
    return true;
}

//---------------------------------------------------------
static void on_cmd_client_event(app_ctx_t *app, const struct epoll_event *event)
{
    (void) app;
    cmd_client_t *cli = event->data.ptr;

    if (event->events & EPOLLIN) {
        while (true) {
            const size_t free_space = sizeof(cli->rx_buf) - cli->rx_len;
            if (free_space == 0) {
                LOG(ERROR, "cmd rx buffer overflow (fd:%d)\n", cli->fd);
                cmd_remove_client(cli);
                return;
            }

            const ssize_t n = recv(cli->fd, cli->rx_buf + cli->rx_len, free_space, 0);
            if (n < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    break;
                }
                if (errno == EINTR) {
                    continue;
                }
                cmd_remove_client(cli);
                return;
            }
            if (n == 0) {
                cmd_remove_client(cli);
                return;
            }
            cli->rx_len += (size_t) n;
        }

        if (!cmd_process_rx_stream(cli)) {
            cmd_remove_client(cli);
            return;
        }
    }

    if (event->events & (EPOLLERR | EPOLLHUP | EPOLLRDHUP)) {
        cmd_remove_client(cli);
        return;
    }

    if (event->events & EPOLLOUT) {
        if (!cmd_flush_tx(cli)) {
            cmd_remove_client(cli);
        }
    }
}

//---------------------------------------------------------
static void on_cmd_accept_event(app_ctx_t *app, const struct epoll_event *event)
{
    (void) app;
    (void) event;

    while (true) {
        struct sockaddr_in cli_addr;
        socklen_t cli_len = sizeof(cli_addr);

        if (m_cmd_srv.total_clients >= CMD_MAX_CLIENTS) {
            const int drop_sock = accept(m_cmd_srv.listen_fd, NULL, NULL);
            if (drop_sock == -1) {
                break;
            }
            close(drop_sock);
            continue;
        }

        const int cli_fd = accept(m_cmd_srv.listen_fd, (struct sockaddr *) &cli_addr, &cli_len);
        if (cli_fd == -1) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
            }
            if (errno == EINTR || errno == ECONNABORTED) {
                continue;
            }
            LOG(ERROR, "cmd accept error: %s\n", strerror(errno));
            break;
        }

        socket_set_nonblocking(cli_fd);
        socket_set_tcp_options(cli_fd);

        cmd_client_t *cli = calloc(1, sizeof(cmd_client_t));
        if (!cli) {
            close(cli_fd);
            continue;
        }

        cli->fd = cli_fd;
        cli->epoll_fd = m_cmd_srv.epoll_fd;
        cli->epol.on_event = on_cmd_client_event;

        struct epoll_event ev = {
                .events = EPOLLIN | EPOLLET | EPOLLRDHUP,
                .data.ptr = cli,
        };
        if (epoll_ctl(m_cmd_srv.epoll_fd, EPOLL_CTL_ADD, cli_fd, &ev) < 0) {
            close(cli_fd);
            free(cli);
            continue;
        }
        cli->next = m_cmd_srv.clients;
        if (m_cmd_srv.clients) {
            m_cmd_srv.clients->prev = cli;
        }
        m_cmd_srv.clients = cli;
        m_cmd_srv.total_clients++;
        DBG_DEBUG("cmd client connected from %s (fd:%d)\n", inet_ntoa(cli_addr.sin_addr), cli_fd);
    }
}

//---------------------------------------------------------
void core_cmd_close(int epoll_fd)
{
    while (m_cmd_srv.clients) {
        cmd_remove_client(m_cmd_srv.clients);
    }
    if (m_cmd_srv.listen_fd >= 0) {
        if (epoll_fd >= 0) {
            epoll_ctl(epoll_fd, EPOLL_CTL_DEL, m_cmd_srv.listen_fd, NULL);
        }
        close(m_cmd_srv.listen_fd);
        m_cmd_srv.listen_fd = -1;
    }
    m_cmd_srv.epoll_fd = -1;
}

//---------------------------------------------------------
bool core_cmd_init(int epoll_fd)
{
    m_cmd_srv.port = cfg()->cmd_port;
    m_cmd_srv.epoll_fd = epoll_fd;
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        LOG(ERROR, "cmd socket() failed: %s\n", strerror(errno));
        return false;
    }
    const int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    socket_set_nonblocking(fd);
    struct sockaddr_in addr = {
            .sin_family = AF_INET,
            .sin_port = htons((uint16_t)m_cmd_srv.port),
            .sin_addr.s_addr = INADDR_ANY,
    };
    if (bind(fd, (struct sockaddr *) &addr, sizeof(addr)) < 0) {
        LOG(ERROR, "cmd bind(port:%d) failed: %s\n", m_cmd_srv.port, strerror(errno));
        close(fd);
        return false;
    }
    if (listen(fd, SOMAXCONN) < 0) {
        LOG(ERROR, "cmd listen() failed: %s\n", strerror(errno));
        close(fd);
        return false;
    }
    m_cmd_srv.listen_fd = fd;
    m_cmd_srv.epol.on_event = on_cmd_accept_event;
    struct epoll_event ev = {
            .events = EPOLLIN | EPOLLET,
            .data.ptr = &m_cmd_srv,
    };
    if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, fd, &ev) < 0) {
        LOG(ERROR, "cmd epoll_ctl(ADD) failed: %s\n", strerror(errno));
        core_cmd_close(epoll_fd);
        return false;
    }
    LOG(INFO, "Command server listening on port %d\n", m_cmd_srv.port);
    DBG_INFO("Command server started on port %d\n", m_cmd_srv.port);
    return true;
}
