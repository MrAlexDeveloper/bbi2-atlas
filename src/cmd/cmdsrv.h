/**
  \file   cmd.h
  \brief  Command interface to esz7
*/

#ifndef CMD__H
#define CMD__H

#include <stdbool.h>

#include "cmdsrv_t.h"

#define CMD_PORT 8100

cmd_srv_t *cmd_srv();
bool  cmd_server_init(uint16_t port);
void  cmd_server_close(void);
bool  cmd_server_epoll_registration(void);
void  cmd_server_epoll_deregistration(void);

#endif // CMD__H
