//
// Created by LAV on 23.10.2026.
//

#ifndef HEARTBEAT_H
#define HEARTBEAT_H

#include <stdbool.h>
#include <pthread.h>
#include <threads.h>

typedef enum {
    NONE,
    EXPORT,
    UNEXPORT,
} GPIO_EXPORT;

typedef struct heartbeat_t
{
    pthread_mutex_t mutex;
    pthread_condattr_t condattr;
    pthread_cond_t cond;
    thrd_t thread;
    bool running;
    bool shuttingdown;

    int gpio_base;
    int gpio_pin;
    char gpio_pin_value_fname[64];
} heartbeat_t;

#define HEARTBEAT_PIN 13

heartbeat_t *heartbeat(void);
bool heartbeat_run(void);
void heartbeat_thread_stop(void);
void heartbeat_mulfunction_led(void);

#endif // HEARTBEAT_H
