/**
\file   sig.h
  \author Aleksey Lekhtin
  \date   Dec  24, 2026
  \brief  catch signals
*/

#ifndef SIGNALS__H
#define SIGNALS__H

#include <stdbool.h>

typedef enum signal_action_t
{
    SIGNAL_DISABLE = 0,
    SIGNAL_ENABLE
} signal_action_t;

void signal_set_action(signal_action_t mode, int *fd);
bool signal_got_stop(void);
const char *signal_name(int sig);

#endif // SIGNALS__H
