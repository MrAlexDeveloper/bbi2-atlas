/**
\file   sig.h
  \author Aleksey Lekhtin
  \date   April 4, 2024
  \brief  catch signals
*/

#ifndef SIGNALS__H
#define SIGNALS__H

#include <stdbool.h>

void set_general_signal_action(void);
void setup_server_signal_action(int fd);
const char *signal_name(int sig);
bool got_stop(void);

#endif // SIGNALS__H
