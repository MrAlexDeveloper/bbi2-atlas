#ifndef ATLAS_WITS_H
#define ATLAS_WITS_H

#include <stdbool.h>
#include "wits_t.h"

wits_t *wits(void);

bool wits_init(int epoll_fd);
void wits_close(int epoll_fd);

void wits_packet_init(void);
void wits_packet_free(void);
void wits_create_packet(void);
void wits_send_data(void);

#endif // ATLAS_WITS_H
