//
// Created by LAV on 21.12.2026.
//

#ifndef EPOLL_H
#define EPOLL_H
#include <stdbool.h>

#include "epol_t.h"

epoll_t *epl(void);
int epoll_fd(void);
bool epoll_init(void);
void epoll_close(void);

#endif // EPOLL_H
