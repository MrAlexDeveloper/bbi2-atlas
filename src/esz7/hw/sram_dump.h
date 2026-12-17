//
// Created by LAV on 01.12.2026.
//

#ifndef SRAM_DUMP_H
#define SRAM_DUMP_H

#include <stdbool.h>

bool sram_do_dump();
void sram_set_do_dump(bool status);

bool sram_dump_create();
void sram_dump_close();

#endif //SRAM_DUMP_H
