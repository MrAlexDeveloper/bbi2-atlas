/**
  \file   adc_sysfs.c
  \author Aleksey Lekhtin
  \date   Jul 22 2024
  \brief  I/O event notification facility
 */

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>

#include "adc_sysfs.h"
#include "dbg.h"
#include "log.h"

// static pthread_mutex_t epl_mutex = PTHREAD_MUTEX_INITIALIZER;

//---------------------------------------------------------
static adc_epoll_t m_adc_epoll = {
    .size = sizeof(m_adc_epoll.file) / sizeof(m_adc_epoll.file[0]),
    .file = {
        {.filename = ADC_EVENT_FILENAME1, .fname = ADC_EVENT_FNAME1, .fd = -1},
        {.filename = ADC_EVENT_FILENAME2, .fname = ADC_EVENT_FNAME2, .fd = -1},
        {.filename = ADC_EVENT_FILENAME3, .fname = ADC_EVENT_FNAME3, .fd = -1},
        {.filename = ADC_EVENT_FILENAME4, .fname = ADC_EVENT_FNAME4, .fd = -1},
    }
};

//---------------------------------------------------------
adc_epoll_t *adc_epoll(void)
{
    return &m_adc_epoll;
}

//---------------------------------------------------------
size_t adc_epoll_size(void)
{
    return m_adc_epoll.size;
}

#if 0
//---------------------------------------------------------
void adc_epoll_close_use_lock()
{
    DBG_DEBUG("lock epl_mutex\n");
    pthread_mutex_lock(&epl_mutex);
    adc_epoll_close();
    DBG_DEBUG("unlock epl_mutex\n");
    pthread_mutex_unlock(&epl_mutex);
}
#endif

//---------------------------------------------------------
const char *adc_epoll_event_name(const struct epoll_event *event)
{
    if (event->events & EPOLLIN) {
        return "EPOLLIN";
    }
    if (event->events & EPOLLOUT) {
        return "EPOLLOUT";
    }
    if (event->events & EPOLLPRI) {
        return "EPOLLPRI";
    }
    if (event->events & EPOLLHUP) {
        return "EPOLLHUP";
    }
    if (event->events & EPOLLERR) {
        return "EPOLLERR";
    }
    return "UNKNW";
}

//---------------------------------------------------------
int adc_epoll_find_event_file(const int fd)
{
    // actually return values is [-1,1..4]

    // DBG(9, "lock epl_mutex");
    // pthread_mutex_lock(&epl_mutex); // TODO Is a lock actually needed?
    int channel = -1;
    if (adc_epoll()->file[0].fd == fd) {
        channel = adc_epoll()->file[0].channel;
    } else if (adc_epoll()->file[1].fd == fd) {
        channel = adc_epoll()->file[1].channel;
    } else if (adc_epoll()->file[2].fd == fd) {
        channel = adc_epoll()->file[2].channel;
    } else if (adc_epoll()->file[3].fd == fd) {
        channel = adc_epoll()->file[3].channel;
    }
    // DBG(9, "unlock epl_mutex");
    // pthread_mutex_unlock(&epl_mutex);
    return channel;
}

//---------------------------------------------------------
bool adc_epoll_read_event_file(const adc_epoll_file_t *file)
{
    // read event to reset him activation
    if (!file) {
        return false;
    }
    char buf[256] = {0};
    if (file->fd < 0) {
        LOG(ERROR, "ISSUE! event fd: %d (%s)\n", file->fd, file->fname);
        DBG_ERROR("ERROR: on event fd: %d (%s)\n", file->fd, file->fname);
        return true;
    }
    lseek(file->fd, 0, SEEK_SET);
    const ssize_t sz = read(file->fd, buf, sizeof(buf));
    if (sz == -1) {
        const char *errstr = strerror(errno);
        LOG(ERROR, "event fd: %d(%s) %s\n", file->fd, file->fname, errstr);
        DBG_ERROR("ERROR: on event fd: %d(%s) %s\n", file->fd, file->fname, errstr);
        // event_fd = -1; // TODO - should a file be disabled if an error occurred within it?
        return false;
    }

    DBG_VERBOSE("read on event fd:%d(%s) nbytes:%d %.*s%s", file->fd, file->fname, sz, sz, buf,
                (buf[sz-1] == '\n' ? "" : "\n"));
    return true;
}

//---------------------------------------------------------
bool adc_epoll_write_event_files(void)
{
    bool ok = true;
    for (size_t i = 0; i < m_adc_epoll.size; i++) {
        if (m_adc_epoll.file[i].fd >= 0) {
            DBG_TRACE("epol file[%d] fd: %d\n", i, m_adc_epoll.file[i].fd);
            lseek(m_adc_epoll.file[i].fd, 0, SEEK_SET);
            const char *buf = "x0a5ebaca";
            const int buflen = (int)strlen(buf);
            const int ret = write(m_adc_epoll.file[i].fd, buf, buflen);
            if (ret == -1 || ret != buflen) {
                DBG_TRACE("\nERROR: epl[%d] write fd:%d. errno:%d (%s)\n\n", i, m_adc_epoll.file[i].fd, errno,
                          strerror(errno));
                ok = false;
            }
        }
    }
    return ok;
}

//---------------------------------------------------------
bool adc_epoll_checkin(void)
{
    const bool ok = adc_epoll_open();
    adc_epoll_close();
    if (!ok) {
        return false;
    }
    return ok;
}

//---------------------------------------------------------
void adc_epoll_close(void)
{
    // adc_epoll_write_event_files();
    for (size_t i = 0; i < m_adc_epoll.size; i++) {
        if (m_adc_epoll.file[i].fd >= 0) {
            DBG_TRACE("close epoll event file[%d]: %d%s\n", i,
                      m_adc_epoll.file[i].fd, (m_adc_epoll.file[i].fd == -1 ? " - skip" : ""));
            const int err = close(m_adc_epoll.file[i].fd);
            if (err) {
                const int e = errno;
                LOG(ERROR, "event fd[%d]: %d. err: %d - %s\n", i, m_adc_epoll.file[i].fd, e, strerror(e));
                DBG_ERROR("ERROR: event fd[%d]: %d. err: %d - %s\n", i, m_adc_epoll.file[i].fd, e, strerror(e));
            }
        }
        m_adc_epoll.file[i].fd = -1;
    }
}

//---------------------------------------------------------
bool adc_epoll_open(void)
{
    adc_epoll_close();

    char buf[64] = {0};
    for (size_t i = 0; i < m_adc_epoll.size; i++) {
        m_adc_epoll.file[i].channel = (int)(i + 1);
        m_adc_epoll.file[i].fd = open(m_adc_epoll.file[i].filename, O_RDWR); // O_RDONLY
        if (m_adc_epoll.file[i].fd == -1) {
            const int e = errno;
            LOG(CRITICAL, "can't open '%s' (%s)\n", m_adc_epoll.file[i].filename, strerror(e));
            DBG_ERROR("\nERROR: can't open '%s'\n", m_adc_epoll.file[i].filename);
            DBG_ERROR("%s\n", strerror(e));
            DBG_ERROR("%s\n", "it seems 'esz7' module was not loaded before !!!");
            adc_epoll_close();
            return false;
        }
        DBG_TRACE("open %s (event_file_fd:%d)\n", m_adc_epoll.file[i].filename, m_adc_epoll.file[i].fd);

        // need to make an idle read event after opening file
        lseek(m_adc_epoll.file[i].fd, 0, SEEK_SET);
        const ssize_t sz = read(m_adc_epoll.file[i].fd, buf, sizeof(buf));
        if (sz == -1) {
            const int e = errno;
            LOG(ERROR, "read '%s' (%s)\n", m_adc_epoll.file[i].filename, strerror(e));
            DBG_ERROR("ERROR: read '%s'\n", m_adc_epoll.file[i].filename);
            DBG_ERROR("%s\n", strerror(e));
            adc_epoll_close();
            return false;
        }
    }
    return true;
}
