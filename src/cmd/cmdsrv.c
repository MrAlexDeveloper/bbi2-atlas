/**
  \file   cmd.c
  \brief  The ESZ7 command server (non-blocking epoll)
*/

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "adc_ctx.h"
#include "cmdsrv_t.h"
#include "cmd_pkt.h"
#include "cmdsrv.h"
#include <math.h>
#include <threads.h>

#include "dbg.h"
#include "epol.h"
#include "hexdump.h"
#include "log.h"

static cmd_srv_t m_cmd_srv = {
        .name = "CMD",
        .fd = -1,
        .port = CMD_PORT,
        .clients = 0,
};

//---------------------------------------------------------
cmd_srv_t *cmd_srv()
{
    return &m_cmd_srv;
}

//---------------------------------------------------------
static void set_nonblocking(const int fd)
{
    const int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    DBG_TRACE("set NONBLOCK\n");
}

//---------------------------------------------------------
static void set_socket_option(const int fd)
{
    const int optval = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, (char *) &optval, sizeof(optval));
    DBG_TRACE("[Worker] set SO_REUSEADDR  : %d\n", optval);

    setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &optval, sizeof(optval));
    DBG_TRACE("[Worker] set SO_KEEPALIVE  : %d\n", optval);

    const int keepidle = 10;
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &keepidle, sizeof(keepidle)); // ping on tcp level
    DBG_TRACE("[Worker] set TCP_KEEPIDLE  : %d\n", keepidle);

    const int keepintvl = 3;
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &keepintvl, sizeof(keepintvl));
    DBG_TRACE("[Worker] set TCP_KEEPINTVL : %d\n", keepintvl);

    const int keepcnt = 3;
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &keepcnt, sizeof(keepcnt));
    DBG_TRACE("[Worker] set TCP_KEEPCNT   : %d\n", keepcnt);

    const int nodelay = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
    DBG_TRACE("[Worker] set TCP_NODELAY   : %d\n", nodelay);
}

//---------------------------------------------------------
static void cmd_remove_client(cmd_client_t *cli)
{
    if (!cli) {
        return;
    }
    mtx_lock(&m_cmd_srv.clients_mutex);
    if (cli->prev) {
        cli->prev->next = cli->next;
    }
    if (cli->next) {
        cli->next->prev = cli->prev;
    }
    if (m_cmd_srv.clients == cli) {
        m_cmd_srv.clients = cli->next;
    }
    mtx_unlock(&m_cmd_srv.clients_mutex);

    if (epoll_fd() >= 0 && cli->fd >= 0) {
        epoll_ctl(epoll_fd(), EPOLL_CTL_DEL, cli->fd, NULL);
    }
    if (cli->fd >= 0) {
        DBG_DEBUG("cmd client disconnected (fd:%d)\n", cli->fd);
        close(cli->fd);
    }
    free(cli);
}

//---------------------------------------------------------
static void close_client(cmd_client_t *client)
{
    if (!client) {
        return;
    }
    mtx_lock(&m_cmd_srv.clients_mutex);
    epoll_ctl(epoll_fd(), EPOLL_CTL_DEL, client->fd, NULL);
    DBG_TRACE("[%s] Client [%s] closed (cli fd:%d)\n", m_cmd_srv.name, client->name, client->fd);
    cmd_remove_client(client);
    m_cmd_srv.total_clients--;
    mtx_unlock(&m_cmd_srv.clients_mutex);
}

//---------------------------------------------------------
static bool cmd_flush_tx(cmd_client_t *cli)
{
    while (cli->tx_beg < cli->tx_len) {
        const size_t nbytes = cli->tx_len - cli->tx_beg;
        const ssize_t sent = send(cli->fd, cli->tx_buf + cli->tx_beg, nbytes, MSG_NOSIGNAL);
        DBG_VERBOSE("[%s] sent %d/%u bytes to fd:%d\n", m_cmd_srv.name, sent, nbytes, cli->fd);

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
    epoll_ctl(epoll_fd(), EPOLL_CTL_MOD, cli->fd, &ev);
    return true;
}

//---------------------------------------------------------
static bool cmd_queue_response(cmd_client_t *cli, const char *data, size_t datalen)
{
    if (!data) {
        return true;
    }

    if (cli->tx_beg > 0) {
        const size_t rem = cli->tx_len - cli->tx_beg;
        memmove(cli->tx_buf, cli->tx_buf + cli->tx_beg, rem);
        cli->tx_len = rem;
        cli->tx_beg = 0;
    }

    if (datalen > sizeof(cli->tx_buf) - cli->tx_len) {
        const char *msg = "cmd tx buffer overflow";
        LOG(ERROR, "%s (fd:%d)\n", msg, cli->fd);
        DBG_ERROR("%s (fd:%d)\n", msg, cli->fd);
        return false;
    }

    memcpy(cli->tx_buf + cli->tx_len, data, datalen);
    cli->tx_len += datalen;

    return cmd_flush_tx(cli);
}

//---------------------------------------------------------
static cmd_pkt_t *command_processing(const char *bytes, size_t nbytes)
{
    char errmsg[256] = {0};
    const cmd_pkt_t *packet = (cmd_pkt_t *) bytes;
    cmd_pkt_dbg_print(packet);

    if (!cmd_pkt_check(bytes, nbytes, errmsg, sizeof(errmsg))) {
        const char *msg = "invalid cmd packet ignored: ";
        LOG(INFO, "%s %s\n", msg, errmsg);
        DBG_ERROR("%s %s\n", msg, errmsg);
        const char *msg2 = "Invalid packet";
        cmd_pkt_t *resp = cmd_pkt_make_cmd(CMD_NONE, msg2, strlen(msg2));
        resp->header.errcode = PKT_WRONG;
        return resp;
    }

    if (packet->cmd == CMD_PING) {
        return cmd_pkt_make_cmd(CMD_PONG, NULL, 0);
    }

    // if (packet->cmd == CMD_GET_DPT_DELAY) {
    //     cmd_pkt_t *resp = cmd_pkt_make_cmd(packet->cmd, NULL, 0);
    //     resp->value = (uint64_t)cfg()->dpt_delay;
    //     return resp;
    // }

    // if (packet->cmd == CMD_SET_DPT_DELAY) {
    //     const uint32_t value = (uint32_t)packet->value;
    //     cmd_pkt_t *resp = cmd_pkt_make_cmd(packet->cmd, NULL, 0);
    //     if (value > 50) {
    //         resp->header.errcode = PKT_WRONG;
    //     } else {
    //         cfg()->dpt_delay = (int)value;
    //         cfg_save_work_status();
    //     }
    //     return resp;
    // }

    // if (packet->cmd == CMD_GET_CH_SWAP) {
    //     cmd_pkt_t *resp = cmd_pkt_make_cmd(packet->cmd, NULL, 0);
    //     resp->value = cfg()->swap_channels12 ? 1 : 0;
    //     return resp;
    // }

    // if (packet->cmd == CMD_SET_CH_SWAP) {
    //     const int value = (int)packet->value;
    //     cmd_pkt_t *resp = cmd_pkt_make_cmd(packet->cmd, NULL, 0);
    //     cfg()->swap_channels12 = (value == 1);
    //     cfg_save_work_status();
    //     return resp;
    // }

    LOG(INFO, "command 0x%02X ignored\n", packet->cmd);
    const char *msg = "Unknown command";
    cmd_pkt_t *resp = cmd_pkt_make_cmd(CMD_NONE, msg, strlen(msg));
    resp->header.errcode = PKT_WRONG;
    return resp;
}

//---------------------------------------------------------
static bool cmd_process_api_cmd(const cmd_client_t *cli, char *out, size_t *outlen)
{
    (void)cli; (void)out; (void)outlen;
#if 0
    const char *cmd = cli->rx_buf + 5;
    DBG_DEBUG("cmd: %s\n", cli->rx_buf);

    // /api/get_bpos
    if (strcmp(cmd, "get_bpos") == 0) {
        snprintf(out, *outlen,
                 "{"
                 "\"status\": \"OK\","
                 "\"msg\": \"ok\","
                 "\"enc1\": \"%d\","
                 "\"block_height\": \"%0.4f\","
                 "\"block_height_u\": \"m\""
                 "}\n",
                 adc_ctx()->enc1, adc_ctx()->bpos_m);
        *outlen = strlen(out);
        return true;
    }

    // /api/set_bpos?bpos=1.4360&enc1=0
    if (strncmp(cmd, "set_bpos?", 9) == 0) {
        char query[128];
        snprintf(query, sizeof(query), "%s", cmd + 9);

        const char *bpos_str = NULL;
        const char *enc1_str = NULL;

        char *saveptr = NULL;
        const char *token = strtok_r(query, "&", &saveptr);
        while (token != NULL) {
            if (strncmp(token, "bpos=", 5) == 0) {
                bpos_str = token + 5;
            } else if (strncmp(token, "enc1=", 5) == 0) {
                enc1_str = token + 5;
            }
            token = strtok_r(NULL, "&", &saveptr);
        }

        if (!bpos_str || *bpos_str == '\0') {
            snprintf(out, *outlen, "{\"status\": \"ERROR\", \"msg\": \"Empty block height value\"}\n");
            *outlen = strlen(out);
            return true;
        }

        // , -> . and %2C
        char num_buf[32];
        size_t j = 0;
        for (size_t i = 0; bpos_str[i] != '\0' && j < sizeof(num_buf) - 1; ++i) {
            if (bpos_str[i] == ',') {
                num_buf[j++] = '.';
            } else if (bpos_str[i] == '%' && bpos_str[i + 1] == '2' &&
                       (bpos_str[i + 2] == 'C' || bpos_str[i + 2] == 'c')) {
                num_buf[j++] = '.';
                i += 2;
            } else {
                num_buf[j++] = bpos_str[i];
            }
        }
        num_buf[j] = '\0';

        char *endptr = NULL;
        errno = 0;
        const float target_m = strtof(num_buf, &endptr);

        if (errno != 0 || endptr == num_buf || *endptr != '\0' || isnan(target_m) || isinf(target_m)) {
            snprintf(out, *outlen,
                     "{\"status\": \"ERROR\", \"msg\": \"Invalid command format\", \"cmd\": \"%s\"}\n", cmd);
            *outlen = strlen(out);
            return true;
        }

        // TODO ?
        (void) enc1_str;

        const int32_t new_enc1 = calc_encoder_from_height_m(target_m);
        adc_ctx()->enc1 = new_enc1;
        adc_ctx_set_encoder1(new_enc1);
        const float bpos_m = calc_block_height_m(new_enc1);
        adc_ctx()->bpos_m = bpos_m;

        snprintf(out, *outlen,
                 "{"
                 "\"status\": \"OK\","
                 "\"enc1\": \"%d\","
                 "\"block_height\": \"%0.4f\","
                 "\"block_height_u\": \"m\""
                 "}\n",
                 (int) new_enc1, bpos_m);
        *outlen = strlen(out);
        return true;
    }
#endif
    return false;
}

//---------------------------------------------------------
static bool cmd_process_rx_stream(cmd_client_t *cli)
{
    if (debug_level == TRACE_LEVEL_TRACE && cli->rx_len < sizeof(cmd_pkt_t)) {
        DBG_TRACE("hexdump:\n");
        print_hexdump0(cli->rx_buf, cli->rx_len);
    } else if (debug_level == TRACE_LEVEL_VERBOSE) {
        DBG_VERBOSE("hexdump:\n");
        print_hexdump0(cli->rx_buf, (cli->rx_len > 512 ? 512 : cli->rx_len));
    }

    // 1. api command - one command on request only - tail after \n\n ignored
    if (cli->rx_len >= 5 && memcmp(cli->rx_buf, "/api/", 5) == 0) {
        // minimum: /api/x\n\n (8 bytes)
        if (cli->rx_len >= 8) {
            char *ptr = cli->rx_buf + 5;
            for (size_t i = 0; i <= cli->rx_len - 7; i++, ++ptr) {
                if (*ptr == '\n' && *(ptr + 1) == '\n') {
                    *ptr = '\0';
                    cli->rx_len = 0;

                    char json[256];
                    size_t jsonlen = sizeof(json);
                    if (!cmd_process_api_cmd(cli, json, &jsonlen)) {
                        DBG_WARNING("Unknown or invalid API command\n");
                        return false;
                    }

                    DBG_DEBUG("json: %zu bytes, %s\n", jsonlen, json);
                    return cmd_queue_response(cli, json, jsonlen);
                }
            }
        }
        // the separator \n\n not delivered yet - waiting for next data
        return true;
    }

    // 2. binary command
    size_t offset = 0;
    const size_t fix_sz = sizeof(cmd_pkt_t);
    while (cli->rx_len - offset >= fix_sz) {
        cmd_pkt_t pkt_copy;
        memcpy(&pkt_copy, cli->rx_buf + offset, fix_sz);
        cmd_pkt_ntoh(&pkt_copy);

        if (memcmp(pkt_copy.header.sign, PKT_SIGN, sizeof(PKT_SIGN)) != 0 ||
            pkt_copy.header.hdr_size != sizeof(cmd_pkt_hdr_t)) {
            LOG(ERROR, "BAD CMD PACKET signature/header from fd:%d\n", cli->fd);
            return false;
        }

        const size_t total_pkt_sz = fix_sz + pkt_copy.header.data_len;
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
        cmd_pkt_hton(resp);
        if (!cmd_queue_response(cli, (char *) resp, resp->header.pckt_size)) {
            free(resp);
            return false;
        }
        free(resp);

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
static bool handle_read_events(cmd_client_t *client)
{
    bool got_data = false;

    while (m_cmd_srv.status == CMDSRV_RUN) {
        if (client->has_error) {
            return false;
        }
        const size_t free_space = sizeof(client->rx_buf) - client->rx_len;
        if (free_space == 0) {
            DBG_WARNING("[%s] The client buffer full (cli fd:%d)\n", m_cmd_srv.name, client->fd);
            if (!cmd_process_rx_stream(client)) {
                return false;
            }

            if (sizeof(client->rx_buf) - client->rx_len == 0) {
                DBG_ERROR("[%s] Client buffer overflow, dropping connection (cli fd:%d)\n", m_cmd_srv.name, client->fd);
                return false;
            }
            continue;
        }

        const ssize_t sz = read(client->fd, client->rx_buf + client->rx_len, free_space);
        if (sz == -1) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break; // Kernel buffer is empty — normal exit from the loop
            }
            if (errno == EINTR) {
                continue;
            }
            if (errno == ECONNRESET) {
                DBG_DEBUG("[%s] Client reset connection (ECONNRESET) (cli fd:%d)\n", m_cmd_srv.name, client->fd);
            } else {
                DBG_ERROR("[%s] Socket read error (cli fd:%d): %s\n", m_cmd_srv.name, client->fd, strerror(errno));
            }
            return false;
        }

        if (sz == 0) {
            client->peer_closed = true;
            DBG_DEBUG("[%s] ---- Client close connection (EOF) (cli fd:%d)\n", m_cmd_srv.name, client->fd);
            break;
        }

        client->rx_len += sz;
        got_data = true;
        DBG_TRACE("[%s] got %u bytes from fd:%d\n", m_cmd_srv.name, client->rx_len, client->fd);
    }

    if (got_data) {
        return cmd_process_rx_stream(client);
    }

    return true;
}

//---------------------------------------------------------
static bool handle_write_events(cmd_client_t *client)
{
    if (!cmd_flush_tx(client)) {
        return false;
    }
    if (client->tx_len == 0) {
        struct epoll_event ev = {
                .events = EPOLLIN | EPOLLET | EPOLLRDHUP,
                .data.ptr = client,
        };
        epoll_ctl(epoll_fd(), EPOLL_CTL_MOD, client->fd, &ev);
    }
    return true;
}

static void on_cmd_client_event(const struct epoll_event *event, void *arg)
{
    (void) arg;
    cmd_client_t *client = event->data.ptr;

    DBG_TRACE("got events: 0x%02X%s%s%s%s%s\n", event->events,
              (event->events & EPOLLIN ? " EPOLLIN" : ""),
              (event->events & EPOLLOUT ? " EPOLLOUT" : ""),
              (event->events & EPOLLERR ? " EPOLLERR" : ""),
              (event->events & EPOLLHUP ? " EPOLLHUP" : ""),
              (event->events & EPOLLRDHUP ? " EPOLLRDHUP" : "")
            );

    // 1. Критическая ошибка или полный разрыв соединения
    if (event->events & (EPOLLERR | EPOLLHUP)) {
        DBG_DEBUG("[%s] (EPOLLERR | EPOLLHUP) ---- Client [%s] error/hup (fd:%d) ----\n",
                  m_cmd_srv.name, client->name, client->fd);
        close_client(client);
        return;
    }

    // 2. Читаем запрос и ставим ответ в очередь отправки
    if (event->events & EPOLLIN) {
        DBG_TRACE("[%s] EPOLLIN\n", m_cmd_srv.name);
        if (!handle_read_events(client)) {
            close_client(client);
            return;
        }
    }

    // 3. Досылаем остаток буфера, если прошлый send() вернул EAGAIN
    if (event->events & EPOLLOUT) {
        DBG_TRACE("[%s] EPOLLOUT\n", m_cmd_srv.name);
        if (!handle_write_events(client)) {
            close_client(client);
            return;
        }
    }

    // 4. Фиксируем, что клиент закрыл передачу со своей стороны (FIN)
    if (event->events & EPOLLRDHUP) {
        DBG_TRACE("[%s] EPOLLRDHUP\n", m_cmd_srv.name);
        client->peer_closed = true;
    }

    // 5. Закрываем сокет только когда клиент закончил передачу И наш буфер отправки полностью пуст
    if (client->peer_closed && client->tx_len == 0) {
        DBG_TRACE("[%s] peer was closed ---- Client [%s] disconnected (fd:%d) ----\n",
                  m_cmd_srv.name, client->name, client->fd);
        close_client(client);
    }
}

//---------------------------------------------------------
static void on_cmd_accept_event(const struct epoll_event *event, void *arg)
{
    (void) arg;
    (void) event;

    while (true) {
        struct sockaddr_in cli_addr;
        socklen_t cli_len = sizeof(cli_addr);
        mtx_lock(&m_cmd_srv.clients_mutex);
        const bool limit_reached = (m_cmd_srv.total_clients >= CMD_MAX_CLIENTS);
        mtx_unlock(&m_cmd_srv.clients_mutex);

        if (limit_reached) {
            // Soft DDoS-cancel
            const int drop_sock = accept(m_cmd_srv.fd, NULL, NULL);
            if (drop_sock == -1) {
                break;
            }
            DBG_WARNING("[DoS Protect] Client limit of exceeded (%d). Connection has been dropped (fd %d).\n",
                        CMD_MAX_CLIENTS, drop_sock);
            close(drop_sock);
            continue;
        }

        const int cli_fd = accept(m_cmd_srv.fd, (struct sockaddr *) &cli_addr, &cli_len);
        if (cli_fd == -1) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break; // OS reported - all connection accepted
            }
            if (errno == EINTR || errno == ECONNABORTED) {
                continue; // Do not lose remaining connections in the EPOLLET queue
            }
            DBG_ERROR("ERROR: Accept error (%s)\n", strerror(errno));
            break;
        }

        DBG_DEBUG("\n[%s] ++++ New Client connected from %s (fd:%d)\n", m_cmd_srv.name,
                  inet_ntoa(cli_addr.sin_addr), cli_fd);

        set_nonblocking(cli_fd);
        set_socket_option(cli_fd);

        cmd_client_t *cli = calloc(1, sizeof(cmd_client_t));
        if (!cli) {
            DBG_FATAL("=== oops! malloc failed === \n");
            close(cli_fd);
            continue;
        }
        cli->name = "cli";

        if (epoll_fd() >= 0) {
            struct epoll_event ev = {
                    .events = EPOLLIN | EPOLLET | EPOLLRDHUP,
                    .data.ptr = cli,
            };
            if (epoll_ctl(epoll_fd(), EPOLL_CTL_ADD, cli_fd, &ev) < 0) {
                LOG(ERROR, "[%s] epoll_ctl(%d, EPOLL_CTL_ADD, client fd:%-2d) failed (%s)\n",
                          m_cmd_srv.name, epoll_fd(), cli_fd, strerror(errno));
                close(cli_fd);
                DBG_TRACE("[%s] client closed (cli fd:%d)\n", m_cmd_srv.name, cli_fd);
                free(cli);
                continue;
            }
        }

        cli->fd = cli_fd;

        mtx_lock(&m_cmd_srv.clients_mutex);
        m_cmd_srv.total_clients++;

        cli->next = m_cmd_srv.clients;
        if (m_cmd_srv.clients) {
            m_cmd_srv.clients->prev = cli;
        }
        m_cmd_srv.clients = cli;
        mtx_unlock(&m_cmd_srv.clients_mutex);

        cli->epol.on_event = on_cmd_client_event;
    }
}

//---------------------------------------------------------
void cmd_server_epoll_deregistration(void)
{
    if (m_cmd_srv.fd >= 0) {
        epoll_ctl(epoll_fd(), EPOLL_CTL_DEL, m_cmd_srv.fd, NULL);
    }
}

//---------------------------------------------------------
bool cmd_server_epoll_registration(void)
{
    if (epoll_fd() >= 0) {
        struct epoll_event ev = (struct epoll_event){
                .events = EPOLLIN | EPOLLET,
                .data.ptr = &m_cmd_srv,
        };
        if (epoll_ctl(epoll_fd(), EPOLL_CTL_ADD, m_cmd_srv.fd, &ev) < 0) {
            LOG(ERROR, "[%s] epoll_ctl(%d, EPOLL_CTL_ADD, m_broadcast fd:%-2d) failed (%s)\n",
                      m_cmd_srv.name, epoll_fd(), m_cmd_srv.fd, strerror(errno));
            return false;
        }
        m_cmd_srv.epol.on_event = on_cmd_accept_event;
    }
    return true;
}

//---------------------------------------------------------
void cmd_server_close(void)
{
    mtx_destroy(&m_cmd_srv.clients_mutex);
    while (m_cmd_srv.clients) {
        cmd_remove_client(m_cmd_srv.clients);
    }
    if (m_cmd_srv.fd >= 0) {
        close(m_cmd_srv.fd);
        m_cmd_srv.fd = -1;
    }
}

//---------------------------------------------------------
bool cmd_server_init(const uint16_t port)
{
    m_cmd_srv.port = port;
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        DBG_ERROR("[%s] Failed to create TCP socket: %s\n", m_cmd_srv.name, strerror(errno));
        return false;
    }
    const int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    set_nonblocking(fd);

    struct sockaddr_in addr = {
            .sin_family = AF_INET,
            .sin_addr.s_addr = INADDR_ANY,
            .sin_port = htons((uint16_t)m_cmd_srv.port),
    };
    if (bind(fd, (struct sockaddr *) &addr, sizeof(addr)) < 0) {
        DBG_ERROR("[%s] Failed to bind TCP port %u: %s\n", m_cmd_srv.name, m_cmd_srv.port, strerror(errno));
        close(fd);
        return false;
    }
    if (listen(fd, SOMAXCONN) < 0) {
        DBG_ERROR("[%s] Failed to listen TCP port %u: %s\n", m_cmd_srv.name, m_cmd_srv.port, strerror(errno));
        shutdown(fd, SHUT_RDWR);
        close(fd);
        return false;
    }
    m_cmd_srv.status = CMDSRV_RUN;

    m_cmd_srv.fd = fd;
    mtx_init(&m_cmd_srv.clients_mutex, mtx_plain);

    LOG(INFO, "Command server started on port %u\n", m_cmd_srv.port);
    DBG_INFO("OK [%s] Started on port %u\n", m_cmd_srv.name, m_cmd_srv.port);
    return true;
}
