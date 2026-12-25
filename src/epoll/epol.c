//
// Created by LAV on 21.12.2026.
//

#include <errno.h>
#include <stdbool.h>
#include <unistd.h>

#include "dbg.h"
#include "epol.h"

static epoll_t m_epoll = {
    .fd = -1,
};

//---------------------------------------------------------
epoll_t *epl(void)
{
    return &m_epoll;
}

//---------------------------------------------------------
int epoll_fd(void)
{
    return m_epoll.fd;
}

//---------------------------------------------------------
bool epoll_init(void)
{
    m_epoll.fd = epoll_create1(0);
    if (m_epoll.fd < 0) {
        DBG_ERROR("[Server] epoll_create1() failed. (%s)\n", strerror(errno));
        return false;
    }
    DBG_DEBUG("OK [EPOLL]\n");
    return true;
}

//---------------------------------------------------------
void epoll_close(void)
{
    if (m_epoll.fd >= 0) {
        close(m_epoll.fd);
        m_epoll.fd = -1;
    }
}
