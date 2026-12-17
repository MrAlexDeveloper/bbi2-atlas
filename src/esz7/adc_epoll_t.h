/**
  \file   adc_epoll_t.h
  \brief  ADC I/O types for event notification facility 
*/

#ifndef ADC_EPOLL_T_H
#define ADC_EPOLL_T_H

#include <stddef.h>
#include <stdint.h>
#include "epoll_t.h"

#define EVENTS_EXPECTED 4

typedef struct adc_epoll_file_t
{
    epoll_source_t epol;
    uint8_t channel;
    int fd;
    const char *filename;
    const char *fname;
} adc_epoll_file_t;

typedef struct adc_epoll_t
{
    size_t size;
    adc_epoll_file_t file[EVENTS_EXPECTED];
} adc_epoll_t;

#endif // ADC_EPOLL_T_H
