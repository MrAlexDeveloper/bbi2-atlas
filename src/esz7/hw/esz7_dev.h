/**
    \file   esz7_dev.h
    \author Aleksey Lekhtin
    \date   Dec  2 2026
    \brief  ESZ7_DEV is a device that uses an onboard CPU to interface with an ADC in conjunction with an FPGA
*/

#ifndef ESZ7_DEV__H
#define ESZ7_DEV__H

#include <stdbool.h>

#include "esz7_dev_t.h"

esz7_dev_cfg_t *esz7_dev_cfg(void);

bool esz7_init_adc(void);
bool esz7_dev_adc_start(void);
bool esz7_dev_adc_start_mask(uint8_t ch_mask);
bool esz7_dev_adc_stop(void);
bool esz7_dev_memmap(void);
void esz7_dev_unmemmap(void);
void esz7_check_adc_id(void);
void esz7_dev_setup_registers_address(void *reg_mem_map);
void esz7_dev_clear_registers_address(void);
void esz7_dev_set_scan_period(int channel, uint32_t number);
bool esz7_is_dev_scanning(void);
uint32_t esz7_read_firmware_version(void);

#endif // ESZ7_DEV__H
