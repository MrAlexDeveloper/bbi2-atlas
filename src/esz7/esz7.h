/**
    \file   esz7_dev.h
    \author Aleksey Lekhtin
    \date   18.09.2025
    \brief  Working with the ESZ7 board (featuring the XME0724-20 SoC)
*/

#ifndef ESZ7_H
#define ESZ7_H

#include <stdbool.h>

#include "esz7_dev_t.h"

bool esz7_open(uint16_t npnts);
void esz7_close();
bool esz7_adc_start();
bool esz7_adc_start_mask(uint8_t ch_mask);
bool esz7_adc_stop();

#endif // ESZ7_H
