/**
  \file   cmd_t.h
  \brief  The ESZ7 command server (non-blocking epoll)
*/

#ifndef CMD_T__H
#define CMD_T__H

#define MAX_PCKT_SIZE   1024
#define CMD_BUF_SIZE    (MAX_PCKT_SIZE * 2)
#define CMD_MAX_CLIENTS 16

#include <threads.h>

#include "adc_ctx.h"
#include "epol_t.h"

typedef enum cmdsrv_status_t
{
    CMDSRV_NOT_RUN = (uint8_t)0,
    CMDSRV_RUN,
    CMDSRV_STOP,
    CMDSRV_FAIL

} cmdsrv_status;

typedef struct cmd_client_t
{
    epoll_source_t epol;
    int fd;
    bool has_error;
    const char *name;
    struct cmd_client_t *next;
    struct cmd_client_t *prev;

    char rx_buf[CMD_BUF_SIZE];
    size_t rx_len;

    char tx_buf[CMD_BUF_SIZE];
    size_t tx_len;
    size_t tx_beg;

    bool peer_closed; // The client has closed their side for recording. (EPOLLRDHUP)
} cmd_client_t;

typedef struct cmd_srv_t
{
    epoll_source_t epol;
    cmdsrv_status status;
    int fd;
    int port;
    const char *name;
    //
    mtx_t clients_mutex;
    cmd_client_t *clients;
    int32_t total_clients;
} cmd_srv_t;

#endif // CMD_T__H
