/**
  \file   epoll_t.h
  \brief  Общие типы для событийной модели epoll
*/

#ifndef ATLAS_EPOLL_T_H
#define ATLAS_EPOLL_T_H

#include <stdbool.h>
#include <sys/epoll.h>

typedef struct app_ctx_t
{
    int epoll_fd;
    int stop_fd;
    bool running;
} app_ctx_t;

typedef void (*epoll_cb_t)(app_ctx_t *app, const struct epoll_event *event);

typedef struct epoll_source_t
{
    epoll_cb_t on_event;
} epoll_source_t;

#endif // ATLAS_EPOLL_T_H
