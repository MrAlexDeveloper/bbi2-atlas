/**
  \file   atlas_packet.h
  \author Aleksey Lekhtin
  \date   Apr 20, 2024
  \brief  The Atlas packet procedures
*/

#ifndef PACKET_ATLAS__H_
#define PACKET_ATLAS__H_

bool atlas_packet_init(void);
void atlas_packet_free(void);
void atlas_make_binary_packet(void);

#endif
