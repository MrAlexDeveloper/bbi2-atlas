/**
  \file   wits_t.h
  \brief  Структуры данных WITS для работы в режиме epoll
*/

#ifndef WITS_T_H
#define WITS_T_H

#include <threads.h>
#include <stdint.h>
#include <time.h>

#include "epol_t.h"

#define WITS_MAX_CLIENTS 16
#define WITS_TX_BUF_SIZE 2048

typedef enum WITS_REC_ITEM
{
    WITS_REC_NONE = (uint8_t) 0,
    WITS_WELL_ID = 1,
    WITS_REC_TYPE,
    WITS_REC_PS1,
    WITS_REC_PS2,
    WITS_REC_HKLD,
    WITS_REC_ENC1,
    WITS_REC_ENC2
} WITS_REC_ITEM;

typedef struct wits_packet_t
{
    char *bytes;
    int nmem;
    int nbytes;
} wits_packet_t;

typedef struct wits_cfg_rec_t
{
    WITS_REC_ITEM item;
    int code;
    char text[32];
} wits_cfg_rec_t;

typedef struct wits_config_t
{
    char fname[512];
    char host[64];
    uint16_t port;
    int nrecs;
    wits_cfg_rec_t recs[32];
} wits_config_t;

typedef struct wits_client_t
{
    epoll_source_t epol;
    int fd;
    struct wits_client_t *next;
    struct wits_client_t *prev;

    char tx_buf[WITS_TX_BUF_SIZE];
    size_t tx_len;
    size_t tx_beg;
} wits_client_t;

typedef struct wits_t
{
    epoll_source_t epol;
    int listen_fd;
    const char *name;
    int fd;

    mtx_t clients_mutex;
    wits_client_t *clients;
    int total_clients;

    wits_config_t config;
    wits_packet_t packet;

    struct timespec timestamp;
    struct tm tm;
    uint32_t seqnum;
    uint32_t record_id;
    uint32_t logical_record_type;

    uint32_t send_ok;
    uint32_t send_error;
} wits_t;

#endif // WITS_T_H
