#ifndef ADC_CTX_H
#define ADC_CTX_H

#include <stdbool.h>

#include "adc_ctx_t.h"
#include "epol.h"

adc_ctx_t *adc_ctx(void);
bool adc_ctx_init(void);
bool adc_ctx_epoll_registration(void);
void adc_ctx_epoll_deregistration(void);
void adc_ctx_handle_event(const struct epoll_event *event, void *arg);
void adc_ctx_close(void);
void adc_ctx_set_encoder1(int value);
void adc_ctx_set_encoder2(int value);

#endif // ADC_CTX_H
