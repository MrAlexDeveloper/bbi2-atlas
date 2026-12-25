/**
  \file   sig.c
  \author Aleksey Lekhtin
  \date   April 4, 2024
  \brief  catch signals
*/

#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

#include "dbg.h"
#include "heartbeat.h"
#include "sig.h"

static struct sigaction m_sigact;
static volatile sig_atomic_t m_shuttingdown = 0;
static int *m_fd1 = NULL;

//---------------------------------------------------------
const char *signal_name(const int sig)
{
    if (sig == SIGINT) {
        return "SIGINT";
    }
    if (sig == SIGABRT) {
        return "SIGABRT";
    }
    if (sig == SIGTERM) {
        return "SIGTERM";
    }
    if (sig == SIGPIPE) {
        return "SIGPIPE";
    }
    if (sig == SIGSEGV) {
        return "SIGSEGV";
    }
    if (sig == SIGUSR1) {
        return "SIGUSR1";
    }
    if (sig == SIGUSR2) {
        return "SIGUSR2";
    }
    if (sig == SIGQUIT) {
        return "SIGQUIT";
    }
    static char buf[32];
    snprintf(buf, sizeof(buf), "%d", sig);
    return buf;
}

//---------------------------------------------------------
bool signal_got_stop(void)
{
    return (m_shuttingdown != 0);
}

//---------------------------------------------------------
static void signal_handler(const int sig)
{
    DBG_ALWAYS("\nsignal: %d [ %s ]\n", sig, signal_name(sig));
    m_shuttingdown = 1;
    heartbeat()->shuttingdown = true;
    if (m_fd1 && *m_fd1 >= 0) {
        const uint64_t num = 1;
        write(*m_fd1, &num, sizeof(num));
    }
}

//---------------------------------------------------------
/// Setup signal action and set fd to canceling
/// @param mode 1 - set action enabled, 0 - set action disabled
/// @param fd pointer to a file descriptor (if a signal occurs, the value 1 will be written)
///
void signal_set_action(const signal_action_t mode, int *fd)
{
    sigemptyset(&m_sigact.sa_mask);
    m_sigact.sa_flags = 0;
    m_sigact.sa_handler = SIG_DFL;
    m_fd1 = NULL;

    if (mode == 1) {
        m_sigact.sa_handler = signal_handler;
        DBG_DEBUG("[SIG] signal actions is enabled\n");
        if (fd && *fd >= 0) {
            m_fd1 = fd;
            DBG_DEBUG("[SIG] action for fd:%d has been registered\n", *m_fd1);
        }
    }

    const int sigs[] = {SIGINT, SIGTERM, SIGQUIT, SIGUSR1, SIGUSR2, 0};
    for (int i = 0; sigs[i]; ++i) {
        sigaction(sigs[i], &m_sigact, NULL);
    }
    signal(SIGPIPE, SIG_IGN);
}
