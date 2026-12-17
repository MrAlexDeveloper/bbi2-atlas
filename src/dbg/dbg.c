/**
  \file   dbg.c
  \author Aleksey Lekhtin
  \date   2024/02/01
  \brief  debug features
*/

#include <stdio.h>
#include <string.h>
#include <time.h>
#include <threads.h>

#include "dbg.h"

#include <pthread.h>
////#include <bits/pthreadtypes.h>

int debug_level = 0;
static thread_local char str[32];
static thread_local char bf[64];

static pthread_mutex_t dbg_mutex = PTHREAD_MUTEX_INITIALIZER;

//---------------------------------------------------------
const char *DBG_TYPE(const int level)
{
    if (level == TRACE_LEVEL_VERBOSE) return "V";
    if (level == TRACE_LEVEL_VERBOSE2) return "VV";
    if (level == TRACE_LEVEL_TRACE)   return "T";
    if (level == TRACE_LEVEL_DEBUG)   return "D";
    if (level == TRACE_LEVEL_INFO)    return "i";
    if (level == TRACE_LEVEL_WARNING) return "W";
    if (level == TRACE_LEVEL_ERROR)   return "E";
    if (level == TRACE_LEVEL_FATAL)   return "F";
    if (level == TRACE_LEVEL_ALWAYS)  return "A";
    return "-";
}
//---------------------------------------------------------
void DBG_LOCK()
{
    pthread_mutex_lock(&dbg_mutex);
}

//---------------------------------------------------------
void DBG_UNLOCK()
{
    pthread_mutex_unlock(&dbg_mutex);
}

//---------------------------------------------------------
const char *dbg_gettime__y_m_d__h_m_s()
{
    static struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tm;
    if (localtime_r(&ts.tv_sec, &tm))
    {
        ts.tv_sec += tm.tm_gmtoff;
    }
    //strftime(str, sizeof(str), "%Y-%m-%d %H:%M:%S", &tm);
    strftime(str, sizeof(str), "%H:%M:%S", &tm);
    snprintf(bf, sizeof(bf), "%s.%03ld", str, ts.tv_nsec / 1000000);
    return bf;
}

//---------------------------------------------------------
const char *dbg_funcname(const char *funcname, char *outbuf, const int outbuflen)
{
    static int swidth = 25;
    strncpy(outbuf, funcname, outbuflen - 3);
    //strcat(outbuf, "()");

    int sz = (int)strlen(outbuf);
    int ln = swidth - sz;
    if (ln < 0) ln = 0;
    int i;
    for (i = 0; i < ln; i++)
    {
        outbuf[sz + i] = ' ';
    }
    outbuf[sz + i] = '\0';
    return outbuf;
}
