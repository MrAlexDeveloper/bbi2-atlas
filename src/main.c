/**
    \file   main.c
    \author Aleksey Lekhtin
    \date   May 04, 2024
    \brief  Main procedure (epoll event loop)
*/

#include <errno.h>
#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "adc_epoll.h"
#include "atlas.h"
#include "cfg.h"
#include "cmd.h"
#include "core.h"
#include "dbg.h"
#include "epoll_t.h"
#include "heartbeat.h"
#include "log.h"
#include "sig.h"
#include "utils.h"
#include "wits.h"

enum ENUM_SHMKEY
{
    PROJECT_SHM_KEY = 0x0a5ebaca
};

static int g_shmid = -1;
static void *g_shm_ptr = (void *) -1;

static app_ctx_t m_app = {
        .epoll_fd = -1,
        .stop_fd = -1,
        .running = false,
};
static epoll_source_t m_stop_source;

//---------------------------------------------------------
static void cleanup_shared_memory(void)
{
    if (g_shm_ptr != (void *) -1) {
        shmdt(g_shm_ptr);
    }
    if (g_shmid != -1) {
        struct shmid_ds shm_info;
        if (shmctl(g_shmid, IPC_STAT, &shm_info) == 0) {
            if (shm_info.shm_nattch == 0) {
                shmctl(g_shmid, IPC_RMID, NULL);
            }
        }
    }
}

//---------------------------------------------------------
static int ensure_single_instance(void)
{
    int shmid = shmget(PROJECT_SHM_KEY, sizeof(int), IPC_CREAT | IPC_EXCL | 0666);

    if (shmid == -1 && errno == EEXIST) {
        const int tmp_shmid = shmget(PROJECT_SHM_KEY, sizeof(int), 0666);
        if (tmp_shmid != -1) {
            struct shmid_ds shm_info;
            if (shmctl(tmp_shmid, IPC_STAT, &shm_info) == 0 && shm_info.shm_nattch == 0) {
                shmctl(tmp_shmid, IPC_RMID, NULL);
                shmid = shmget(PROJECT_SHM_KEY, sizeof(int), IPC_CREAT | IPC_EXCL | 0666);
            }
        }
    }

    if (shmid == -1) {
        DBG_ERROR("ERROR: application is already started\n");
        exit(EXIT_FAILURE);
    }

    g_shmid = shmid;
    g_shm_ptr = shmat(g_shmid, NULL, 0);
    if (g_shm_ptr == (void *) -1) {
        DBG_ERROR("ERROR: shmat() failed\n");
        shmctl(g_shmid, IPC_RMID, NULL);
        exit(EXIT_FAILURE);
    }

    atexit(cleanup_shared_memory);
    return 0;
}

//---------------------------------------------------------
static bool check_start_signature(void)
{
    const int num = snprintf(NULL, 0, "%s/.ATLAS", cfg()->appdir);
    if (num <= 0) {
        DBG_FATAL("FATAL: Can't detect signature %s/.ATLAS\n", cfg()->appdir);
        return false;
    }
    const int sz = num + 1;
    char *filename = malloc(sz);
    snprintf(filename, sz, "%s/.ATLAS", cfg()->appdir);
    struct stat st;
    if (stat(filename, &st) != 0) {
        LOG(ERROR, "Can't detect signature %s\n", filename);
        DBG_WARNING("WARNING: Can't detect signature %s\n", filename);
        free(filename);
        return false;
    }
    free(filename);
    return true;
}

//---------------------------------------------------------
static bool main_get_environment(int ac, char *av[])
{
    log_set_enabled(true);
    cfg_get_app_path(ac, av);
    log_open_file(cfg()->logfname);

    if (!check_start_signature()) {
        return false;
    }

    LOG(INFO, "%s/%s %s\n", cfg()->appdir, cfg()->appname, cfg()->args);
    LOG(INFO, "%s\n", version());
    check_byteorder();

    if (cfg()->test_mode == PRINT_CFG) {
        debug_level = 9;
    }

    if (!cfg_read()) {
        return false;
    }

    cfg_print_configuration();
    if (cfg()->test_mode == PRINT_CFG) {
        return false;
    }

    return true;
}

//---------------------------------------------------------
static void on_stop_event(app_ctx_t *app, const struct epoll_event *event)
{
    (void) event;
    uint64_t u = 0;
    const ssize_t res = read(app->stop_fd, &u, sizeof(u));
    (void) res;

    LOG(INFO, "Stop signal received, shutting down...\n");
    DBG_INFO("=== Stop signal received ===\n");
    app->running = false;
}

//---------------------------------------------------------
static bool epoll_init(void)
{
    m_app.epoll_fd = epoll_create1(EPOLL_CLOEXEC);
    if (m_app.epoll_fd < 0) {
        LOG(FATAL, "epoll_create1() failed: %s\n", strerror(errno));
        DBG_ERROR("epoll_create1() failed: %s\n", strerror(errno));
        return false;
    }

    const int efd_flags = (unsigned int) EFD_NONBLOCK | (unsigned int) EFD_CLOEXEC;
    m_app.stop_fd = eventfd(0, efd_flags);
    if (m_app.stop_fd < 0) {
        LOG(FATAL, "eventfd() failed: %s\n", strerror(errno));
        DBG_ERROR("eventfd() failed: %s\n", strerror(errno));
        close(m_app.epoll_fd);
        m_app.epoll_fd = -1;
        return false;
    }

    m_stop_source.on_event = on_stop_event;
    struct epoll_event ev = {
            .events = EPOLLIN,
            .data.ptr = &m_stop_source,
    };
    if (epoll_ctl(m_app.epoll_fd, EPOLL_CTL_ADD, m_app.stop_fd, &ev) < 0) {
        LOG(FATAL, "epoll_ctl(ADD stop_fd) failed: %s\n", strerror(errno));
        close(m_app.stop_fd);
        close(m_app.epoll_fd);
        m_app.stop_fd = -1;
        m_app.epoll_fd = -1;
        return false;
    }

    setup_server_signal_action(m_app.stop_fd);
    return true;
}

//---------------------------------------------------------
static void main_services_stop(void)
{
    core_close(m_app.epoll_fd);
    core_cmd_close(m_app.epoll_fd);
    wits_close(m_app.epoll_fd);
    atlas_stop();
    heartbeat_thread_stop();
    ///// wsa_cleanup();

    setup_server_signal_action(-1);
    set_general_signal_action();

    if (m_app.stop_fd >= 0) {
        if (m_app.epoll_fd >= 0) {
            epoll_ctl(m_app.epoll_fd, EPOLL_CTL_DEL, m_app.stop_fd, NULL);
        }
        close(m_app.stop_fd);
        m_app.stop_fd = -1;
    }
    if (m_app.epoll_fd >= 0) {
        close(m_app.epoll_fd);
        m_app.epoll_fd = -1;
    }
    close_log();
}

//---------------------------------------------------------
int main(int ac, char *av[])
{
    tzset();
    parse_help_args(ac, av);
    if (!cfg_parse_args(ac, av)) {
        return false;
    }
    ensure_single_instance();
    set_general_signal_action();

    if (!main_get_environment(ac, av)) {
        close_log();
        return 1;
    }

    if (!adc_epoll_checkin()) {
        close_log();
        return 2;
    }

    if (!epoll_init()) {
        close_log();
        return 3;
    }

    char *failmsg = "-";
    bool ok = true;

    if (ok) {
        ok = heartbeat_run();
        if (!ok) {
            failmsg = "Failed to initialize Heartbeat service";
        }
    }
    if (ok) {
        ok = atlas_init();
        if (!ok) {
            failmsg = "Failed to initialize Atlas service";
        }
    }
    if (ok) {
        ok = wits_init(m_app.epoll_fd);
        if (!ok) {
            failmsg = "Failed to initialize WITS service";
        }
    }
    if (ok) {
        ok = core_cmd_init(m_app.epoll_fd);
        if (!ok) {
            failmsg = "Failed to initialize command service";
        }
    }
    if (ok) {
        ok = core_init(m_app.epoll_fd);
        if (!ok) {
            failmsg = "Failed to initialize core service";
        }
    }
    if (!ok) {
        LOG(FATAL, "%s\n\n", failmsg);
        DBG_ERROR("%s\n\n", failmsg);
        main_services_stop();
        return 4;
    }

    LOG(INFO, "System started\n\n");
    DBG_INFO("=== System started ===\n");

    struct epoll_event events[64];
    m_app.running = !got_stop();

    while (m_app.running && !got_stop()) {
        const int nfds = epoll_wait(m_app.epoll_fd, events, 64, 1000);
        if (nfds < 0) {
            if (errno == EINTR) {
                continue;
            }
            LOG(ERROR, "ERROR: An error occurred while waiting for events (%s)\n", strerror(errno));
            DBG_ERROR("ERROR: epoll_wait error: %s\n", strerror(errno));
            break;
        }

        for (int i = 0; i < nfds; ++i) {
            const epoll_source_t *src = events[i].data.ptr;
            if (src && src->on_event) {
                src->on_event(&m_app, &events[i]);
            }
            if (!m_app.running || got_stop()) {
                break;
            }
        }
    }

    LOG(INFO, "System finished\n\n");
    main_services_stop();
    DBG_INFO("=== finished ===\n");
    return 0;
}
