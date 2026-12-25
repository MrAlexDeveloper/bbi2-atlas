/**
    \file   esz7_dev.c
    \author Aleksey Lekhtin
    \date   Dec  2 2026
    \brief  ESZ7_DEV is a device that uses an onboard CPU to interface with an ADC in conjunction with an FPGA
*/

#include <stdio.h>

#include "adc.h"
#include "crc_ads125h01.h"
#include "dbg.h"
#include "esz7_dev.h"

//---------------------------------------------------------
static esz7_dev_cfg_t m_esz7_dev_cfg = {
    .fpgafreq   = 100000000, // Gz
    .reg_mode0  = MODE0_DEF,
    .reg_mode1  = MODE1_DEF,
    .reg_mode3  = MODE3_DEF,
    .reg_mode4  = MODE4_DEF,
    .reg_ref    = REF_DEF,
    .scanperiod = 200000,
    .ref        = 2.5f,
    .scale      = 2.5f / (float)((1u << 23u) - 1u),
    .npnts      = 500,
};

//---------------------------------------------------------
esz7_dev_cfg_t *esz7_dev_cfg(void)
{
    return &m_esz7_dev_cfg;
}

//---------------------------------------------------------
static void print_adc_registers(const int channel)
{
    // channel: 1..4
    uint8_t value;
    const uint8_t regs[] = {0, 1, 2, 3, 5, 6, 7, 8, 9, 10, 11, 12, 16, 17, 18};
    for (int i = 0; i < (int)sizeof(regs); i++) {
        const uint8_t reg_num = regs[i];
        if (adc__read_register(channel, reg_num, &value)) {
            DBG_VERBOSE("ADC-%d RegNo %2Xh - 0x%02X %s\n", channel, reg_num, value,
                        adc__print_response_details(reg_num, value));
        } else {
            DBG_VERBOSE("ADC-%d RegNo %2Xh - FAILED\n", channel, reg_num);
            return;
        }
    }
}

//---------------------------------------------------------
static void esz7_print_adc_status(void)
{
    DevStat_t status;
    adc__read_dev_status(&status);
    DBG_TRACE("SCAN: 0x%08X - %s\n", status.value, adc__print_dev_status(&status));
}

//---------------------------------------------------------
/// @brief Inner method to start or stop ADC covertion
/// @param ch_mask channels bit mask \n [0001, 0010, 0100, 1000] \n (0x01 - channel №1, 0x0F - all)
/// @param start to start or stop cobvertion
/// @return 0 - not inited, but it is ok \n (register address not specified yet)
/// @return 1 - actions completed successfully
/// @return -1 - failed
///
static int esz7_dev_start_or_stop(const uint8_t ch_mask, const bool start)
{
    if (!dev_ctrl_addr()) {
        DBG_TRACE("[not inited]\n");
        return 0;
    }
    // channels: 0001 0010 0100 1000 or 0x0F =>  1 2 3 4
    DevCmd_t cmd;
    cmd.bits.CmdOpCode = CmdSetAdcWorkMode;
    cmd.bits.AdcChannels = ch_mask;
    cmd.bits.CmdParam = (start ? 0x0F : 0);
    DBG_TRACE("%s ADC channels - mask: 0x%02X (%d %d %d %d) <= cmd:0x%02X\n", (start ? "start" : "stop "),
              ch_mask,
              (ch_mask & 0x08u) >> 3u,
              (ch_mask & 0x04u) >> 2u,
              (ch_mask & 0x02u) >> 1u,
              (ch_mask & 0x01u),
              cmd.bits.CmdParam);
    DBG_VERBOSE("DevCmd::%p <= 0x%08X\n", (void *)dev_ctrl_addr(), cmd.value);

    adc__write_dev_ctrl(cmd.value);

    bool ok = false;
    while (1) {
        DBG_VERBOSE("adc__wait_ready()\n");
        if (ch_mask & 0x01u) {
            if (!adc__wait_ready(1)) {
                break;
            }
        }
        if (ch_mask & 0x02u) {
            if (!adc__wait_ready(2)) {
                break;
            }
        }
        if (ch_mask & 0x04u) {
            if (!adc__wait_ready(3)) {
                break;
            }
        }
        if (ch_mask & 0x08u) {
            if (!adc__wait_ready(4)) {
                break;
            }
        }
        ok = true;
        break;
    }
    if (!ok) {
        DBG_ERROR("%s FAILED\n", (start ? "start": "stop"));
    } else {
        DBG_TRACE("%s OK\n", (start ? "start": "stop"));
    }
    return (ok ? 1 : -1);
}

//---------------------------------------------------------
void esz7_dev_clear_registers_address(void)
{
    adc__clear_regs_addr();
}

//---------------------------------------------------------
void esz7_dev_setup_registers_address(void *reg_mem_map)
{
    adc__setup_regs_addr(reg_mem_map);
}

//---------------------------------------------------------
void esz7_dev_set_scan_period(const int channel, const uint32_t number)
{
    // channel: 1..4
    if (!dev_ctrl_addr()) {
        return;
    }
    DevCmd_t cmd;
    cmd.bits.CmdOpCode = CmdSetAdcTmr;
    cmd.bits.AdcChannels = channel_to_onehot(channel);
    cmd.bits.CmdParam = number;
    DBG_TRACE("ADC-%d: %u\n", channel, number);
    DBG_VERBOSE("%p <= 0x%08X\n", (void *)dev_ctrl_addr(), cmd.value);
    adc__write_dev_ctrl(cmd.value);
}

//---------------------------------------------------------
void esz7_check_adc_id(void)
{
    // Try to get ADC ID to be sure ADC is online
    uint8_t id[4] = {0};

    int channel;
    for (int num = 0; num < 4; num++) {
        channel = num + 1;
        adc__read_id(channel, &id[num]);
    }

    for (int num = 0; num < 4; num++) {
        if (id[num] != 0) {
            continue;
        }
        channel = num + 1;
        DBG_TRACE("RESET ADC-%d ... \n", channel);
        adc__reset(channel);
    }

    for (int num = 0; num < 4; num++) {
        if (id[num] != 0) {
            continue;
        }
        channel = num + 1;
        adc__read_id(channel, &id[num]);
    }

    for (int num = 0; num < 4; num++) {
        DBG_TRACE("ADC-%d ID: 0x%02X %s\n", num + 1, id[num], (id[num] == 0 ? "- can't read ID" : ""));
    }
}

//---------------------------------------------------------
bool esz7_is_dev_scanning(void)
{
    static DevStat_t status;
    adc__read_dev_status(&status);
    return (status.bits.AdcMode != 0);
}

//---------------------------------------------------------
uint32_t esz7_read_firmware_version(void)
{
    volatile const uint32_t data = *fpga_ver_reg();
    return data;
}

#define ADC_START true
#define ADC_STOP  false

//---------------------------------------------------------
bool esz7_dev_adc_stop(void)
{
    const int ret = esz7_dev_start_or_stop(0x0F, ADC_STOP);
    if (ret != -1 && debug_level > 0) {
        esz7_print_adc_status();
    }
    return (ret == -1 ? false : true);
}

//---------------------------------------------------------
bool esz7_dev_adc_start_mask(const uint8_t ch_mask)
{
    const int ret = esz7_dev_start_or_stop(ch_mask, ADC_START);
    return (ret == -1 ? false : true);
}

//---------------------------------------------------------
bool esz7_dev_adc_start(void)
{
    int ret = esz7_dev_start_or_stop(0x0F, ADC_STOP);
    if (ret != 1) {
        ret = esz7_dev_start_or_stop(0x0F, ADC_START);
    }
    if (ret != -1 && debug_level > 0) {
        esz7_print_adc_status();
    }
    return (ret == -1 ? false : true);
}

//---------------------------------------------------------
bool esz7_init_adc(void)
{
    for (int channel = 1; channel <= 4; channel++) {
        DBG_TRACE("\n=== init ADC-%d\n", channel);

        // channel: 1..4
        const uint8_t mode0_value = m_esz7_dev_cfg.reg_mode0; /* MODE 0 - DataRate & Filter */
        const uint8_t mode1_value = m_esz7_dev_cfg.reg_mode1; /* MODE 1 - Conversion Mode & Conversion Start Delay */
        const uint8_t mode3_value = m_esz7_dev_cfg.reg_mode3; /* MODE 3 - STATUS0 Byte Enable */
        const uint8_t mode4_value = m_esz7_dev_cfg.reg_mode4; /* MODE 4 - Input Switch & PGA Gain */
        const uint8_t refer_value = m_esz7_dev_cfg.reg_ref;   /* REF    - Reference Input Multiplexer */

        int reg_num = RegMode0;
        DBG_TRACE("ADC-%d Reg:%3Xh (%-5s) - 0x%02X\n", channel, reg_num, name_adc_reg(reg_num), mode0_value);
        if (!adc__write_register(channel, reg_num, mode0_value)) {
            return false;
        }

        reg_num = RegMode1;
        DBG_TRACE("ADC-%d Reg:%3Xh (%-5s) - 0x%02X\n", channel, reg_num, name_adc_reg(reg_num), mode1_value);
        if (!adc__write_register(channel, RegMode1, mode1_value)) {
            return false;
        }

        reg_num = RegMode3;
        DBG_TRACE("ADC-%d Reg:%3Xh (%-5s) - 0x%02X\n", channel, reg_num, name_adc_reg(reg_num), mode3_value);
        if (!adc__write_register(channel, RegMode3, mode3_value)) {
            return false;
        }

        reg_num = RegMode4;
        DBG_TRACE("ADC-%d Reg:%3Xh (%-5s) - 0x%02X\n", channel, reg_num, name_adc_reg(reg_num), mode4_value);
        if (!adc__write_register(channel, RegMode4, mode4_value)) {
            return false;
        }

        reg_num = RegRef;
        DBG_TRACE("ADC-%d Reg:%3Xh (%-5s) - 0x%02X\n", channel, reg_num, name_adc_reg(reg_num), refer_value);
        if (!adc__write_register(channel, RegRef, refer_value)) {
            return false;
        }
    }

    if (debug_level >= TRACE_LEVEL_TRACE) {
        puts("");
        for (int adc_num = 1; adc_num <= 4; adc_num++) {
            print_adc_registers(adc_num);
            puts("");
        }
        puts("");
    }

    return true;
}
