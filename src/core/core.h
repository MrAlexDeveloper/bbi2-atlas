/**
  \file   core.h
  \brief  Ядро сбора данных ESZ7 на базе epoll
*/

#ifndef CORE__H
#define CORE__H

#include <stdbool.h>
#include "core_t.h"

core_t *core(void);

bool core_init(int epoll_fd);
void core_close(int epoll_fd);

bool core_cmd_init(int epoll_fd);
void core_cmd_close(int epoll_fd);

#endif // CORE__H

