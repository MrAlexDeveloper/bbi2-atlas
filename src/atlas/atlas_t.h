/**
  \file   atlas_t.h
  \author Aleksey Lekhtin
  \date   2024/02/01
  \brief  Структуры данных для работы с Atlas
*/

#ifndef ATLAS_T__H_
#define ATLAS_T__H_

#include "atlas_packet_t.h"
#include "cfg_t.h"
#include "socket_t.h"

typedef struct atlas_data_value_t
{
    const char *name;
    const char *chart_name;
    int chnum;
    const int32_t *values;
    int32_t avrg;
    float volt_avrg;
    int npnts;
} atlas_data_value_t;

typedef struct atlas_data_t
{
    atlas_data_value_t press1;
    atlas_data_value_t press2;
    atlas_data_value_t hkld;

    const char *enc1_name;
    int32_t encoder1;   // энкодер 1

    const char *enc2_name;
    int32_t encoder2;   // энкодер 2

    int32_t HKLD24bit;  // A2D для веса (Hookload)
    int16_t HKLD16bit;  // A2D downscaled to 16 bit для веса

    const char *bpos_name;

    int npnts;
} atlas_data_t;

typedef struct atlas_t
{
    char serno[32];
    host_t host[3];
    size_t host_total;

    const uint16_t npnts; // 500
    atlas_packet_t packet;

    uint32_t samplenum;
    uint32_t timerange;
    char *telemetry_fname;
    int telemetry_fd; // статистика по данных
    char *telemetry_target_path;
    char *telemetry_tmp_path;
    uint32_t send_ok;
    uint32_t send_error;

    atlas_data_t data;

} atlas_t;

#endif //ATLAS_T__H_
