/**
  \file   cmd.h
  \brief  Command interface to esz7
*/

#ifndef CMD__H
#define CMD__H

#include <stdbool.h>

bool core_cmd_init(int epoll_fd);
void core_cmd_close(int epoll_fd);

#endif // CMD__H
