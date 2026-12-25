//
// Created by LAV on 21.12.2026.
//

#ifndef EPOLL_T__H
#define EPOLL_T__H

#include <sys/epoll.h>

#define MAX_EVENTS 64

typedef void (*epoll_cb_t)(const struct epoll_event *event, void *arg);

typedef struct epoll_source_t
{
    epoll_cb_t on_event;
} epoll_source_t;

typedef struct epol_t
{
    int fd;
 } epoll_t;

#endif // EPOLL_T__H
