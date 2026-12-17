/**
  \file   dbg.h
  \author Aleksey Lekhtin
  \date   2024/02/01
  \brief  debug features
*/

#ifndef DBG__H
#define DBG__H

#include <stdio.h>
#include <string.h>

extern int debug_level;
void DBG_LOCK();
void DBG_UNLOCK();
const char *DBG_TYPE(int level);

#ifndef NODEBUG

const char *dbg_funcname(const char *funcname, char *outbuf, int outbuflen);
const char *dbg_gettime__y_m_d__h_m_s();

#define TRACE_LEVEL_VERBOSE2   8
#define TRACE_LEVEL_VERBOSE    7
#define TRACE_LEVEL_TRACE      6
#define TRACE_LEVEL_DEBUG      5
#define TRACE_LEVEL_INFO       4
#define TRACE_LEVEL_WARNING    3
#define TRACE_LEVEL_ERROR      2
#define TRACE_LEVEL_FATAL      1
#define TRACE_LEVEL_ALWAYS     0

#define DBG_MAX(a, b) ((a) > (b) ? (a) : (b))

#if defined(NODEBUG)

#define DBG_ALWAYS(...)
#define DBG_FATAL(...)
#define DBG_ERROR(...)
#define DBG_WARNING(...)
#define DBG_INFO(...)
#define DBG_DEBUG(...)
#define DBG_VERBOSE(...)
#define DBG_VERBOSE2(...)

#else

#define DBG_ALWAYS(...)     DBGIMPL(TRACE_LEVEL_ALWAYS, __VA_ARGS__)
#define DBG_FATAL(...)      DBGIMPL(TRACE_LEVEL_FATAL, __VA_ARGS__)
#define DBG_ERROR(...)      DBGIMPL(TRACE_LEVEL_ERROR, __VA_ARGS__)
#define DBG_WARNING(...)    DBGIMPL(TRACE_LEVEL_WARNING, __VA_ARGS__)
#define DBG_INFO(...)       DBGIMPL(TRACE_LEVEL_INFO, __VA_ARGS__)
#define DBG_DEBUG(...)      DBGIMPL(TRACE_LEVEL_DEBUG, __VA_ARGS__)
#define DBG_TRACE(...)      DBGIMPL(TRACE_LEVEL_TRACE, __VA_ARGS__)
#define DBG_VERBOSE(...)    DBGIMPL(TRACE_LEVEL_VERBOSE, __VA_ARGS__)
#define DBG_VERBOSE2(...)   DBGIMPL(TRACE_LEVEL_VERBOSE2, __VA_ARGS__)

#endif

#define DBGIMPL(LEVEL, FORMAT, ...) \
do { \
    if ((LEVEL) < TRACE_LEVEL_INFO || (LEVEL) <= debug_level) { \
        DBG_LOCK(); \
        char _func_name_[64]; \
        const char *_t_i_m_ = dbg_gettime__y_m_d__h_m_s(); \
        dbg_funcname(__func__, _func_name_, sizeof(_func_name_)); \
        char *_ptr_ = _func_name_ + strlen(_func_name_); \
        while (*_ptr_ == ' ' || *_ptr_ == '\t') { \
            *_ptr_ = '\0'; \
            --_ptr_; \
        } \
        char _buf_[1024*64]; \
        if (*#__VA_ARGS__) {    \
                snprintf(_buf_, sizeof(_buf_), FORMAT"%s", ##__VA_ARGS__, ""); \
                int _o_f_f_ = 0; \
                if (_buf_[0] == '\n') { \
                    printf("%s","\n"); \
                    _o_f_f_ = 1; \
                } \
                printf("%s [%s] L%04u %s %s", _t_i_m_, DBG_TYPE(LEVEL), __LINE__, _func_name_, _buf_ + _o_f_f_); \
            } else { \
                const char *_strptr_ = FORMAT""; \
                if (strlen(_strptr_) > 0) { \
                    if (_strptr_[0] == '\n') { \
                        printf("%s","\n"); \
                        _strptr_++; \
                    } \
                    printf("%s [%s] L%04u %s %s", _t_i_m_, DBG_TYPE(LEVEL), __LINE__, _func_name_, _strptr_); \
                } else {\
                    printf("%s","\n"); \
                } \
            } \
            DBG_UNLOCK(); \
        } \
    } while(0)

#else

#define DBG(LEVEL, FORMAT, ...)

#endif // NODEBUG

#endif // DBG__H
