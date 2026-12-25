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

#include "atlas.h"
#include "adc_sysfs.h"
#include "cfg.h"
#include "cmdsrv.h"
#include "dbg.h"
#include "epol.h"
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

typedef struct main_ctx_t
{
    epoll_source_t epoll_source;
    int stop_fd;
    bool running;
} main_ctx_t;

static main_ctx_t m_app = {
        .running = false,
        .stop_fd = -1,
};

//---------------------------------------------------------
static void system_malfunction(void)
{
    sync();
    heartbeat_mulfunction_led();
    const char *msg = "===== SYSTEM MALFUNCTION =====";
    LOG(CRITICAL, "%s\n", msg);
    DBG_FATAL("\n%s\n", msg);
    //system_reboot();
}

#if 0
//---------------------------------------------------------
static void system_reboot(void)
{
    const char *msg = "===== FORCED SYSTEM RESTART =====";
    LOG(CRITICAL, "%s%s\n", msg, (settings()->use_reboot_if_fails ? "" : " (banned)"));
    DBG_FATAL("\n%s%s\n", msg, (settings()->use_reboot_if_fails ? "" : " (banned)"));
    sync();
    nanosleep(&(struct timespec){.tv_sec = 3}, NULL);
    if (settings()->use_reboot_if_fails) {
        // reboot(RB_AUTOBOOT); // immediate hard reset - usually dangerous
        execl("/sbin/reboot", "reboot", (char *) NULL);
        nanosleep(&(struct timespec){.tv_nsec = 500 * 1000 * 1000}, NULL);
    }
}
#endif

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

    if (shmid == -1) {
        if (errno == EEXIST) {
            const int id = shmget(PROJECT_SHM_KEY, sizeof(int), 0666);
            if (id != -1) {
                struct shmid_ds shm_info;
                if (shmctl(id, IPC_STAT, &shm_info) == 0) {
                    if (shm_info.shm_nattch == 0) {
                        // nattch == 0 - remove zombie
                        shmctl(id, IPC_RMID, NULL);
                        shmid = shmget(PROJECT_SHM_KEY, sizeof(int), IPC_CREAT | IPC_EXCL | 0666);
                    }
                }
            }
        }
    }

    if (shmid == -1) {
        printf("\n%s [F] [Main] ERROR: application is already started\n\n", dbg_gettime__y_m_d__h_m_s());
        exit(EXIT_FAILURE);
    }

    g_shmid = shmid;
    g_shm_ptr = shmat(g_shmid, NULL, 0);
    if (g_shm_ptr == (void *) -1) {
        printf("%s [F] [Main] ERROR: shmat() failed", dbg_gettime__y_m_d__h_m_s());
        shmctl(g_shmid, IPC_RMID, NULL);
        exit(EXIT_FAILURE);
    }

    // autocleaner
    atexit(cleanup_shared_memory);
    return 0;
}

//---------------------------------------------------------
static bool check_start_signature(void)
{
    const int num = snprintf(NULL, 0, "%s/.ATLAS", cfg()->appdir);
    if (num > 0) {
        const int sz = num + 1;
        char *filename = malloc(sz);
        snprintf(filename, sz, "%s/.ATLAS", cfg()->appdir);
        struct stat st;
        if (stat(filename, &st) == 0) {
            free(filename);
            return true;
        }
    }

    const char *msg = "Can't detect signature";
    DBG_FATAL("FATAL: %s %s/.ATLAS\n", msg, cfg()->appdir);
    LOG(FATAL, "%s %s/.ATLAS\n\n", msg, cfg()->appdir);
    return false;
}

//---------------------------------------------------------
static bool settings_load(void)
{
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
static void on_stop_event(const struct epoll_event *event, void *arg)
{
    (void) event;
    main_ctx_t *m = arg;
    uint64_t u = 0;
    read(m->stop_fd, &u, sizeof(u));
    LOG(INFO, "Stop signal received, shutting down...\n");
    DBG_INFO("[MAIN] === Stop signal received ===\n");
    m->running = false;
}

//---------------------------------------------------------
static void main_event_deregistration(void)
{
    if (m_app.stop_fd >= 0) {
        if (epoll_fd() >= 0) {
            epoll_ctl(epoll_fd(), EPOLL_CTL_DEL, m_app.stop_fd, NULL);
        }
        close(m_app.stop_fd);
        m_app.stop_fd = -1;
    }
}

//---------------------------------------------------------
static bool main_event_registration(void)
{
    const int efd_flags = (unsigned int) EFD_NONBLOCK | (unsigned int) EFD_CLOEXEC;
    m_app.stop_fd = eventfd(0, efd_flags);
    if (m_app.stop_fd < 0) {
        LOG(FATAL, "[MAIN] event registaration for stop fd signal failed: %s\n", strerror(errno));
        return false;
    }
    m_app.epoll_source.on_event = on_stop_event;
    DBG_TRACE("[MAIN] stop fd: %d\n", m_app.stop_fd);
    signal_set_action(SIGNAL_ENABLE, &m_app.stop_fd);
    return true;
}

//---------------------------------------------------------
static void epoll_events_deregistration(void)
{
    DBG_TRACE("+\n");

    main_event_deregistration();
    adc_ctx_epoll_deregistration();
    cmd_server_epoll_deregistration();
    wits_epoll_deregistration();
}

//---------------------------------------------------------
static bool epoll_events_registration(void)
{
    bool ok = true;

    if (ok) {
        ok = adc_ctx_epoll_registration();
    }

    if (ok) {
        ok = cmd_server_epoll_registration();
    }

    if (ok) {
        ok = wits_epoll_registration();
    }

    if (ok) {
        ok = main_event_registration();
    }

    return ok;
}

//---------------------------------------------------------
static void close_services(void)
{
    DBG_TRACE("[MAIN] close services...\n");
    signal_set_action(SIGNAL_DISABLE, NULL);
    epoll_events_deregistration();
    cmd_server_close();
    adc_ctx_close();
    wits_close();
    atlas_close();
    heartbeat_thread_stop();
    epoll_close();
    close_log();
}

//---------------------------------------------------------
static bool start_services(void)
{
    DBG_DEBUG("+\n");
    bool ok = true;

    signal_set_action(SIGNAL_ENABLE, NULL);

    if (ok) {
        ok = adc_epoll_checkin();
    }

    if (ok) {
        ok = epoll_init();
    }

    if (ok) {
        ok = heartbeat_run();
    }

    if (ok) {
        ok = atlas_init();
    }

    if (ok) {
        ok = wits_init();
    }

    if (ok) {
        adc_ctx()->settings.use_negative = cfg()->use_negative;
        ok = adc_ctx_init();
    }

    if (ok) {
        ok = cmd_server_init(cfg()->cmd_port);
    }

    if (ok) {
        ok = epoll_events_registration();
    }

    if (!ok) {
        const char *msg = "Something wrong while initialize system";
        LOG(CRITICAL, "%s\n\n", msg);
        DBG_ERROR("\nERROR: %s\n\n", msg);
        return false;
    }

    DBG_INFO("Services started\n\n");
    return true;
}

//---------------------------------------------------------
static void events_worker(void)
{
    struct epoll_event events[64];
    m_app.running = !signal_got_stop();

    while (m_app.running && !signal_got_stop()) {
        const int nfds = epoll_wait(epoll_fd(), events, 64, 1000); // 1000ms
        if (nfds < 0) {
            if (errno == EINTR) {
                // interrupted by signal - it's normal
                continue;
            }
            LOG(ERROR, "ERROR: An error occurred while waiting for events (%s)\n", strerror(errno));
            DBG_ERROR("\n[MAIN] ERROR: epoll_wait fatal error (%s)\n\n", strerror(errno));
            break;
        }

        for (int i = 0; i < nfds; ++i) {
            const epoll_source_t *src = events[i].data.ptr;
            if (src && src->on_event) {
                src->on_event(&events[i], &m_app);
            }
            if (!m_app.running || signal_got_stop()) {
                break;
            }
        }
    }
}

//---------------------------------------------------------
int main(int ac, char *av[])
{
    tzset();
    parse_help_options(ac, av);
    ensure_single_instance();
    cfg_get_app_path(ac, av);
    log_open_file(cfg()->logfname);
    log_set_enabled(true);

    if (!parse_options(ac, av)) {
        return false;
    }
    DBG_INFO("[Main] start %s\n", basename(av[0]));
    DBG_INFO("[Main] %s\n", version());

    if (!settings_load()) {
        close_log();
        return 1;
    }

    if (!start_services()) {
        close_services();
        system_malfunction();
        return 1;
    }

    DBG_INFO("=== System started ===\n");

    events_worker();

    LOG(INFO, "System finished\n\n");
    close_services();
    DBG_INFO("=== finished ===\n");
    return 0;
}
