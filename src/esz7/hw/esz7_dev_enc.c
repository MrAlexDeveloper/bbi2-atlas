/**
    \file   esz7_dev_enc.c
    \author Aleksey Lekhtin
    \date   13.11.2025
    \brief  Данные с энкодеров на ESZ7 плате (с XME0724-20 Soc)
*/

#include <stdio.h>

#include "dbg.h"
#include "esz7_dev_enc.h"

#include <stdint.h>

#include "esz7_dev_regs.h"

static volatile int32_t *enc0_data_reg = NULL;
static volatile int32_t *enc1_data_reg = NULL;
static volatile int32_t *enc0_pos_reg = NULL;
static volatile int32_t *enc1_pos_reg = NULL;
static volatile uint32_t *encs_deb_reg = NULL; // debounce

//---------------------------------------------------------
void esz7_dev_clear_enc_addr()
{
    enc0_data_reg = NULL;
    enc1_data_reg = NULL;
    encs_deb_reg = NULL;
    enc0_pos_reg = NULL;
    enc1_pos_reg = NULL;
}

//---------------------------------------------------------
void esz7_dev_setup_enc_addr(void *mem)
{
    enc0_data_reg = ((volatile int32_t *)((char *)mem + ENC0_ADDR));
    enc1_data_reg = ((volatile int32_t *)((char *)mem + ENC1_ADDR));
    encs_deb_reg = ((volatile uint32_t *)((char *)mem + ENCDEB_ADDR));
    enc0_pos_reg = ((volatile int32_t *)((char *)mem + ENCLOAD0_ADDR));
    enc1_pos_reg = ((volatile int32_t *)((char *)mem + ENCLOAD1_ADDR));

    DBG_DEBUG("Enc0 Data reg:     %p (0x%02x)\n", (void *)enc0_data_reg, ENC0_ADDR);
    DBG_DEBUG("Enc1 Data reg:     %p (0x%02x)\n", (void *)enc1_data_reg, ENC1_ADDR);
    DBG_DEBUG("Encs Debounce reg: %p (0x%02x)\n", (void *)encs_deb_reg, ENCDEB_ADDR);
    DBG_DEBUG("Enc0 Position reg: %p (0x%02x)\n", (void *)enc0_pos_reg, ENCLOAD0_ADDR);
    DBG_DEBUG("Enc1 Position reg: %p (0x%02x)\n", (void *)enc1_pos_reg, ENCLOAD1_ADDR);
}

//---------------------------------------------------------
void esz7_get_encoders(Encoders_t *encoders)
{
    encoders->enc1 = *enc0_data_reg;
    encoders->enc2 = *enc1_data_reg;
}

//---------------------------------------------------------
void esz7_dev_set_encoder_position(const encoder_type_t enctype, int value)
{
    if (enctype == ENCODER_BLOCKPOS) {
        *enc0_pos_reg = value;
    } else if (enctype == ENCODER_HOOKLOAD) {
        *enc1_pos_reg = value;
    }
}
