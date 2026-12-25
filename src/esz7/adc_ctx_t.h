//
// Created by LAV on 01.12.2026.
//

#ifndef ADC_CTX_T_H
#define ADC_CTX_T_H

#include <stdbool.h>

#include "sram_t.h"

#define ADC_MAX_POINTS 500

#if ADC_MAX_POINTS < SRAM_MAX_RECS
#define ADC_POINTS ADC_MAX_POINTS
#else
#define ADC_POINTS SRAM_MAX_RECS
#endif

typedef struct adc_ctx_settings_t
{
    bool use_negative;
    uint8_t dpt_delay;

} adc_ctx_settings_t;

typedef struct adc_ctx_channel_t
{
    const char *name;
    int32_t values[ADC_POINTS];
    int32_t avrg;
    float volt[ADC_POINTS];
    float volt_avrg;
    int32_t prev[ADC_POINTS];
    bool has_prev;
    int32_t last_valid;
} adc_ctx_channel_t;

typedef struct adc_ctx_t
{
    adc_ctx_settings_t settings;

    bool initialized;
    bool enabled;
    uint8_t adc_channels_mask; // 0x03 (2 channels) or 0x07 (3 channels)
    uint8_t got_channels;
    int8_t cur_bundle; // -1: ожидание первого канала; 0..1: индекс собираемого бандла
    uint32_t frame_seq;
    uint16_t npnts;

    // Double buffer for channel-1 (pumps) - only for Dual Pressure Transducer
    adc_ctx_channel_t ch[4];

    int32_t enc1;
    int32_t enc2;

} adc_ctx_t;

#endif // ADC_CTX_T_H
