/**
  \file   atlas.h
  \author Aleksey Lekhtin
  \date   2024/02/01
  \brief  Работа с Atlas
*/

#ifndef ATLAS__H_
#define ATLAS__H_

#include <stdbool.h>

#include "atlas_t.h"

atlas_t *atlas(void);
bool atlas_init(void);
void atlas_close(void);
void atlas_data_send(void);
void write_telemetry(void);
void close_telemetry(void);
void atlas_process_adc_frame(void);
#endif // ATLAS__H_
