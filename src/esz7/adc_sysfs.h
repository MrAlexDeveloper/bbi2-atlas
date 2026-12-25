/**
  \file   adc_sysfs.h
  \author Aleksey Lekhtin
  \date   Jul 22 2024
  \brief  I/O event notification facility for ADC
 */

#ifndef ADC_EPOLL_H
#define ADC_EPOLL_H

#include "adc_sysfs_t.h"

#include <stdbool.h>
#include <sys/epoll.h>

#define ADC_EVENT_FILENAME1 "/sys/devices/soc0/amba/43c00000.esz7/event1"
#define ADC_EVENT_FNAME1 "event1"

#define ADC_EVENT_FILENAME2 "/sys/devices/soc0/amba/43c00000.esz7/event2"
#define ADC_EVENT_FNAME2 "event2"

#define ADC_EVENT_FILENAME3 "/sys/devices/soc0/amba/43c00000.esz7/event3"
#define ADC_EVENT_FNAME3 "event3"

#define ADC_EVENT_FILENAME4 "/sys/devices/soc0/amba/43c00000.esz7/event4"
#define ADC_EVENT_FNAME4 "event4"

#define EVENTS_EXPECTED 4

adc_epoll_t *adc_epoll(void);
size_t adc_epoll_size(void);

bool adc_epoll_open(void);
void adc_epoll_close(void);
bool adc_epoll_checkin(void);

int adc_epoll_find_event_file(int fd);
bool adc_epoll_read_event_file(const adc_epoll_file_t *file);
bool adc_epoll_write_event_files(void);
const char *adc_epoll_event_name(const struct epoll_event *event);

#endif // ADC_EPOLL_H
