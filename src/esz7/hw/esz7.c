/**
    \file   esz7_dev.c
    \author Aleksey Lekhtin
    \date   18.09.2025
    \brief  Working with the ESZ7 board (featuring the XME0724-20 SoC)
*/

#include <stdio.h>

#include "dbg.h"
#include "esz7.h"

//#include "adc_ctx_t.h"
#include "esz7_dev.h"
#include "sram.h"

//---------------------------------------------------------
bool esz7_adc_stop(void)
{
    return esz7_dev_adc_stop();
}

//---------------------------------------------------------
bool esz7_adc_start(void)
{
    return esz7_dev_adc_start();
}

//---------------------------------------------------------
bool esz7_adc_start_mask(const uint8_t ch_mask)
{
    return esz7_dev_adc_start_mask(ch_mask);
}

//---------------------------------------------------------
void esz7_close(void)
{
    esz7_dev_unmemmap();
}

//---------------------------------------------------------
bool esz7_open(const uint16_t npnts)
{
    esz7_dev_cfg()->npnts = npnts;

    if (!esz7_dev_memmap()) {
        return false;
    }
    if (!esz7_adc_stop()) {
        return false;
    }
    esz7_check_adc_id();
    if (!esz7_init_adc()) {
        return false;
    }
    sram_init(esz7_dev_cfg()->npnts);
    for (int channel = 1; channel <= 4; channel++) {
        sram_clear_bundle_ready(channel, -1); // -1 => all
    }

    //---------------------------------
    DBG_TRACE("FPGA Firmware Version: %08Xh\n", esz7_read_firmware_version());

    const double expected_period = 1.0f;               // 1 second now!
    const uint32_t scanperiod = esz7_dev_cfg()->scanperiod; // default - 1 sec for 500 points at 100MHz
    DBG_TRACE("-- set SCAN period - %u ticks (%u shots/%0.2fsec)\n",
                scanperiod, (uint32_t) ((double) esz7_dev_cfg()->fpgafreq / scanperiod * expected_period),
                expected_period);

    for (int channel = 1; channel <= 4; channel++) {
        esz7_dev_set_scan_period(channel, scanperiod);
    }

    DBG_TRACE();
    return true;
}
