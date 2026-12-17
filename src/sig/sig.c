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
#include "log.h"
#include "sig.h"

static struct sigaction m_general_sigact;
static struct sigaction m_server_sigact;

static int m_context_fd = -1;
static volatile sig_atomic_t m_general_stop = 0;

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
    static char buf[ 32 ];
    snprintf(buf, sizeof(buf), "%d", sig);
    return buf;
}

//---------------------------------------------------------
static void server_signal_handler(const int sig)
{
    (void)sig;
    m_general_stop = 1;
    heartbeat()->shuttingdown = true;

    if (m_context_fd != -1) {
        const uint64_t stop_signal = 1;
        const ssize_t res = write(m_context_fd, &stop_signal, sizeof(stop_signal));
        (void)res;
    }
}

//---------------------------------------------------------
void setup_server_signal_action(const int fd)
{
    sigemptyset(&m_server_sigact.sa_mask);
    m_server_sigact.sa_flags = 0;
    m_server_sigact.sa_handler = SIG_DFL;

    if (fd != -1) {
        m_server_sigact.sa_handler = server_signal_handler;
    }
    m_context_fd = fd;

    const int sigs[ ] = { SIGINT, SIGTERM, SIGQUIT, SIGUSR1, SIGUSR2, 0 };
    for (int i = 0; sigs[ i ]; ++i) {
        sigaction(sigs[ i ], &m_server_sigact, NULL);
    }
    signal(SIGPIPE, SIG_IGN);
}

//---------------------------------------------------------
bool got_stop(void)
{
    return (m_general_stop != 0);
}

//---------------------------------------------------------
static void general_exit(const int sig)
{
    DBG_ALWAYS("\nsignal: %d [ %s ]\n", sig, signal_name(sig));
    m_general_stop = 1;
    heartbeat()->shuttingdown = true;
}

//---------------------------------------------------------
void set_general_signal_action(void)
{
    sigemptyset(&m_general_sigact.sa_mask);
    m_general_sigact.sa_flags = 0;
    m_general_sigact.sa_handler = general_exit;

    const int sigs[ ] = { SIGINT, SIGTERM, SIGQUIT, SIGUSR1, SIGUSR2, 0 };
    for (int i = 0; sigs[ i ]; ++i) {
        sigaction(sigs[ i ], &m_general_sigact, NULL);
    }
    signal(SIGPIPE, SIG_IGN);
}
