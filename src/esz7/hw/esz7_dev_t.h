/**
    \file   esz7_dev_t.h
    \author Aleksey Lekhtin
    \date   Dec  2 2026
    \brief  ESZ7_DEV is a device that uses an onboard CPU to interface with an ADC in conjunction with an FPGA
*/

#ifndef ESZ7_DEV_T_H
#define ESZ7_DEV_T_H

#include <stdbool.h>
#include <stdint.h>

typedef struct mem_cfg_t
{
    void *reg_mem_map;
    void *sram_map[4];
} mem_cfg_t;

typedef struct esz7_dev_cfg_t
{
    mem_cfg_t mem;
    uint32_t fpgafreq;      // Gz
    uint8_t reg_mode0;
    uint8_t reg_mode1;
    uint8_t reg_mode3;
    uint8_t reg_mode4;
    uint8_t reg_ref;
    uint32_t scanperiod;    // ticks until fpgafreq is great than zero
    //
    float ref;             // reference voltage
    float scale;           // scale coefficient to reference
    //
    uint16_t npnts;
} esz7_dev_cfg_t;

#endif // ESZ7_DEV_T_H
