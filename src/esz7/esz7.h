#ifndef ESZ7_H
#define ESZ7_H

#include <stdbool.h>
#include <stdint.h>
#include "esz7_dev_t.h"

bool esz7_open(uint16_t npnts);
void esz7_close(void);
bool esz7_adc_start(void);
bool esz7_adc_start_mask(uint8_t channels);
bool esz7_adc_stop(void);

#endif // ESZ7_H
