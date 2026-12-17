/**
  \file   core_t.h
  \brief  Структуры данных для работы с ESZ7 в режиме epoll
*/

#ifndef CORE_T__H
#define CORE_T__H

#include <stdbool.h>
#include <stdint.h>

#define MAX_NPNTS 500

typedef struct points_t
{
    int channel;
    int32_t points[MAX_NPNTS]; // Текущие отсчёты
    int32_t prev[MAX_NPNTS];   // Буфер предыдущего кадра для задержки dpt_delay
    bool has_prev;
    int32_t last_valid; // Защита от сбойных слов АЦП
    int32_t *R;         // Указатель на актуальный буфер чтения (для совместимости с atlas_packet.c)
    int64_t sum;
    int32_t avrg;
    float avrg_volt;
} points_t;

typedef struct core_data_t
{
    int32_t HKLD24bit;  // A2D для веса (Hookload)
    int16_t HKLD16bit;  // A2D downscaled to 16 bit для веса
    int32_t encoder1;   // энкодер 1 (BPOS)
    int32_t encoder2;   // энкодер 2
    int max_npnts;      // 500
    points_t values[4]; // Данные 4 каналов АЦП
} core_data_t;

typedef struct core_t
{
    bool initialized;
    uint16_t npnts;
    uint8_t got_channels;
    int8_t cur_bundle; // Синхронизация бандлов (0..1) между каналами
    core_data_t data;
} core_t;

#endif // CORE_T__H
