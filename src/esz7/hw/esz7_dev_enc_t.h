/**
    \file   esz7_dev_enc_t.h
    \author Aleksey Lekhtin
    \date   03.12.2025
    \brief  Данные с энкодеров на ESZ7 плате (с XME0724-20 Soc)
*/
#ifndef ENC_T_H
#define ENC_T_H
#include <stdint.h>

typedef enum encoder_type_t
{
    ENCODER_BLOCKPOS = (uint8_t)0,
    ENCODER_HOOKLOAD
} encoder_type_t;

typedef struct Encoders_t
{
    int32_t enc1;
    int32_t enc2;
} Encoders_t;

#endif // ENC_T_H
