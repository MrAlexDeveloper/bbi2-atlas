#include <stdio.h>
#include "dbg.h"
#include "esz7.h"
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
bool esz7_adc_start_mask(const uint8_t channels)
{
    return esz7_dev_adc_start_mask(channels);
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
        sram_clear_bundle_ready(channel, -1);
    }

    DBG_DEBUG("FPGA Firmware Version: %08Xh\n", esz7_read_firmware_version());

    const uint32_t scanperiod = esz7_dev_cfg()->scanperiod;
    for (int channel = 1; channel <= 4; channel++) {
        esz7_dev_set_scan_period(channel, scanperiod);
    }

    return true;
}
