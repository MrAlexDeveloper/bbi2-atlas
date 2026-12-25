/**
    \file   adc.h
    \author Aleksey Lekhtin
    \date   18.09.2025
    \brief  Работа с АЦП установленном на ESZ7 плате (с XME0724-20 Soc)
*/
#ifndef ADC_H
#define ADC_H

#include <stdint.h>
#include <stdbool.h>

#include "adc_t.h"

#define MODE0_DEF 0x70    /** 0x70 - 19.2kSPS & Sinc1 */
#define MODE1_DEF 0x11    /** Pulse & 50us */
#define MODE3_DEF 0x40    /** STATUS0 enabled */
#define MODE4_DEF 0x04    /** Input Switch/Gain - External / Gain:1.0 */
#define REF_DEF   0x0A    /** External */

volatile DevCmd_t *dev_ctrl_addr(void);
volatile DevStat_t *dev_stat_addr(void);
volatile uint32_t *fpga_ver_reg(void);
void adc__write_dev_ctrl(uint32_t raw_cmd);

void adc__setup_regs_addr(void *reg_mem_map);
void adc__clear_regs_addr(void);
bool adc__read_register(int channel, reg_map_t reg_num, uint8_t *value);
bool adc__write_register(int channel, reg_map_t reg_num, uint8_t value);
bool adc__reset(int channel);
bool adc__read_id(int channel, uint8_t *id);
void adc__read_dev_status(DevStat_t *status);
const char *adc__print_dev_status(const DevStat_t *status);
const char *adc__print_response_details(uint8_t reg_num, uint8_t value);
bool adc__wait_ready(int channel);

uint8_t channel_to_onehot(uint8_t channel);
const char *name_adc_cmd(uint8_t cmdcode);
const char *name_adc_reg(uint8_t reg_num);

#endif // ADC_H
