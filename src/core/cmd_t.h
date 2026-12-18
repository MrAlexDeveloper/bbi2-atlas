/**
  \file   cmd_t.h
  \brief  The ESZ7 command server (non-blocking epoll)
*/

#ifndef CMD_T__H
#define CMD_T__H

#include "epoll_t.h"

#define MAX_PCKT_SIZE   1024
#define CMD_BUF_SIZE    (MAX_PCKT_SIZE * 2)
#define CMD_MAX_CLIENTS 16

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

#endif // CMD_T__H
