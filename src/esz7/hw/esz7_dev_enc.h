/**
    \file   esz7_dev_enc.h
    \author Aleksey Lekhtin
    \date   03.12.2025
    \brief  Data from encoders on the ESZ7 board (with an XME0724-20 SoC)
*/
#ifndef ENC_H
#define ENC_H

#include "esz7_dev_enc_t.h"

void esz7_dev_setup_enc_addr(void *mem);
void esz7_dev_clear_enc_addr();
void esz7_dev_set_encoder_position(encoder_type_t enctype, int value);
void esz7_get_encoders(Encoders_t *encoders);

#endif // ENC_H
