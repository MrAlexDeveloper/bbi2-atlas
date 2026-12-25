//
// Created by LAV on 23.10.2026.
//

#include "dbg.h"
#include "heartbeat.h"
#include "log.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <threads.h>
#include <unistd.h>
#include <sys/stat.h>

enum
{
    DELAY_FLASH   = 150,
    DELAY_BETWEEN = 150,
    DELAY_PAUSE   = 1000 - DELAY_FLASH - DELAY_BETWEEN,
};

static heartbeat_t m_heartbeat = {
    .running      = false,
    .shuttingdown = false,
    .gpio_base    = -1,
    .gpio_pin     = -1,
};

//---------------------------------------------------------
heartbeat_t *heartbeat(void)
{
    return &m_heartbeat;
}

//---------------------------------------------------------
static int thr_sleep_absolute(heartbeat_t *hb, struct timespec *next_time, const long ms)
{
    pthread_mutex_lock(&hb->mutex);
    if (hb->shuttingdown) {
        pthread_mutex_unlock(&hb->mutex);
        return 1;
    }

    next_time->tv_sec += (ms / 1000);
    next_time->tv_nsec += (ms % 1000) * 1000000L;

    if (next_time->tv_nsec >= 1000000000L) {
        next_time->tv_sec++;
        next_time->tv_nsec -= 1000000000L;
    }

    int rc = 0;
    while (!hb->shuttingdown && rc == 0) {
        rc = pthread_cond_timedwait(&hb->cond, &hb->mutex, next_time);
    }

    const int should_close = hb->shuttingdown;
    pthread_mutex_unlock(&hb->mutex);
    return should_close;
}

//---------------------------------------------------------
static int looking_for_gpio_base(void)
{
    struct dirent *entry;
    char path[1024];
    char label[64];
    int base = -1;
    const char *gpio_system_name = "/sys/class/gpio";
    DIR *dir = opendir(gpio_system_name);
    if (!dir) {
        DBG_ERROR("ERROR: Can't open %s\n", gpio_system_name);
        LOG(ERROR, "Can't open %s\n", gpio_system_name);
        return -1;
    }

    while ((entry = readdir(dir)) != NULL) {
        if (strncmp(entry->d_name, "gpiochip", 8) == 0) {
            snprintf(path, sizeof(path), "%s/%s/label", gpio_system_name, entry->d_name);
            FILE *fd = fopen(path, "r");
            if (fd) {
                if (fscanf(fd, "%63s", label) == 1 && strcmp(label, "zynq_gpio") == 0) {
                    fclose(fd);
                    snprintf(path, sizeof(path), "%s/%s/base", gpio_system_name, entry->d_name);
                    fd = fopen(path, "r");
                    if (fd) {
                        char buf[64];
                        if (fgets(buf, sizeof(buf), fd) != NULL) {
                            char *endptr = NULL;
                            errno = 0;
                            const long val = strtol(buf, &endptr, 10);
                            if (endptr != buf && errno != ERANGE && val >= INT_MIN && val <= INT_MAX) {
                                base = (int)val;
                            } else {
                                base = -1;
                                DBG_ERROR("ERROR: Can't get gpio base address from %s\n", path);
                                LOG(ERROR, "Can't get gpio base address from %s\n", path);
                            }
                        }
                        fclose(fd);
                        break;
                    }
                } else {
                    fclose(fd);
                }
            }
        }
    }
    closedir(dir);
    return base;
}

//---------------------------------------------------------
static bool export_gpio_led(heartbeat_t *hb, const GPIO_EXPORT mode)
{
    if (hb->gpio_base == -1) {
        hb->gpio_base = looking_for_gpio_base();
        if (hb->gpio_base == -1) {
            return false;
        }
        hb->gpio_pin = hb->gpio_base + HEARTBEAT_PIN;
    }

    if (mode == EXPORT) {
        DBG_TRACE("gpio base pin number: %d, pin-%d, gpio: %d\n",
                  hb->gpio_base, HEARTBEAT_PIN, hb->gpio_pin);
    }

    char gpio_pin_name[32];
    char gpio_pin_fname[64];
    char gpio_pin_direction_fname[64];
    snprintf(gpio_pin_name, sizeof(gpio_pin_name), "%d", hb->gpio_pin);
    snprintf(gpio_pin_fname, sizeof(gpio_pin_fname), "/sys/class/gpio/gpio%d", hb->gpio_pin);
    snprintf(gpio_pin_direction_fname, sizeof(gpio_pin_direction_fname), "/sys/class/gpio/gpio%d/direction",
             hb->gpio_pin);
    snprintf(hb->gpio_pin_value_fname, sizeof(hb->gpio_pin_value_fname), "/sys/class/gpio/gpio%d/value",
             hb->gpio_pin);

    if (mode == EXPORT) {
        struct stat st;
        if (stat(gpio_pin_fname, &st) != 0) {
            const char *filename = "/sys/class/gpio/export";
            const int fd = open(filename, O_WRONLY);
            if (fd < 0) {
                DBG_ERROR("ERROR: can't open gpio subsystem (%s)\n", filename);
                LOG(ERROR, "can't open gpio subsystem (%s)\n", filename);
                return false;
            }
            const ssize_t wr = write(fd, gpio_pin_name, strlen(gpio_pin_name));
            close(fd);
            if (wr < 0) {
                DBG_ERROR("ERROR: can't export gpio pin %s (%s)\n", gpio_pin_name, strerror(errno));
                LOG(ERROR, "can't export gpio pin %s (%s)\n", gpio_pin_name, strerror(errno));
                return false;
            }
        }

        if (stat(gpio_pin_direction_fname, &st) != 0) {
            DBG_ERROR("ERROR: gpio pin-%d filename not found (%s)\n", HEARTBEAT_PIN, gpio_pin_direction_fname);
            LOG(ERROR, "gpio pin-%d filename not found (%s)\n", hb->gpio_pin, gpio_pin_direction_fname);
            return false;
        }

        const int fd = open(gpio_pin_direction_fname, O_RDWR);
        if (fd < 0) {
            DBG_ERROR("ERROR: can't open gpio pin direction\n");
            LOG(ERROR, "can't open gpio pin direction\n");
            return false;
        }

        char buf[32] = {0};
        if (read(fd, buf, sizeof(buf) - 1) == -1) {
            DBG_ERROR("ERROR: can't read current direction status\n");
            LOG(ERROR, "can't read current direction status\n");
            close(fd);
            return false;
        }

        char *p = strpbrk(buf, "\r\n");
        if (p) {
            *p = '\0';
        }

        if (strcasecmp(buf, "out") != 0) {
            if (write(fd, "out", 3) < 0) {
                DBG_ERROR("ERROR: can't set gpio direction to out (%s)\n", strerror(errno));
                LOG(ERROR, "can't set gpio direction to out (%s)\n", strerror(errno));
                close(fd);
                return false;
            }
        }
        close(fd);
        return true;
    }

    if (mode == UNEXPORT) {
        int fd = open(hb->gpio_pin_value_fname, O_RDWR);
        if (fd != -1) {
            (void)write(fd, "0\n", 2);
            close(fd);
        }

        const char *filename = "/sys/class/gpio/unexport";
        fd = open(filename, O_WRONLY);
        if (fd == -1) {
            DBG_ERROR("ERROR: can't open gpio subsystem (%s)\n", filename);
            LOG(ERROR, "can't open gpio subsystem (%s)\n", filename);
            return false;
        }
        const ssize_t ret = write(fd, gpio_pin_name, strlen(gpio_pin_name));
        if (ret < 0) {
            DBG_ERROR("ERROR: can't close gpio subsystem correct (%s)\n", strerror(errno));
        } else {
            DBG_TRACE("gpio subsystem closed\n");
        }
        close(fd);
        hb->gpio_base = -1;
        hb->gpio_pin = -1;
        hb->gpio_pin_value_fname[0] = '\0';
        return true;
    }

    DBG_ERROR("ERROR: invalid exporting mode %d\n", (int)mode);
    LOG(ERROR, "invalid exporting mode %d\n", (int)mode);
    return false;
}

//---------------------------------------------------------
static int heartbeat_led_toggle(heartbeat_t *hb)
{
    static int failed = 0;
    DBG_VERBOSE2("pin value file: '%s'\n", hb->gpio_pin_value_fname);
    const int fd = open(hb->gpio_pin_value_fname, O_RDWR);
    if (fd == -1) {
        DBG_TRACE("ERROR: can't open gpio subsystem %s - %s\n", hb->gpio_pin_value_fname, strerror(errno));
        if (!failed) {
            LOG(ERROR, "can't open gpio subsystem %s - %s\n", hb->gpio_pin_value_fname, strerror(errno));
            failed = 1;
        }
        return -1;
    }
    DBG_VERBOSE2("[tid:%08lX] --- pin value fd: %d\n", pthread_self(), fd);

    char buf[8] = {0};
    if (read(fd, buf, sizeof(buf) - 1) == -1) {
        const int err = errno;
        DBG_VERBOSE2("ERROR: can't read pin-%d status - %s\n", HEARTBEAT_PIN, strerror(err));
        if (!failed) {
            LOG(ERROR, "can't read pin-%d status - %s\n", HEARTBEAT_PIN, strerror(err));
            failed = 1;
        }
        close(fd);
        return -1;
    }

    char *p = strpbrk(buf, "\r\n");
    if (p) {
        *p = '\0';
    }

    int light_status;
    ssize_t ret;
    if (strncmp(buf, "1", 1) == 0) {
        ret = write(fd, "0\n", 2);
        DBG_VERBOSE2("[tid:%08lX] --- pin: %s -> write '0' to fd: %d\n", pthread_self(), buf, fd);
        light_status = 0;
    } else {
        ret = write(fd, "1\n", 2);
        DBG_VERBOSE2("[tid:%08lX] --- pin: %s -> write '1' to fd: %d\n", pthread_self(), buf, fd);
        light_status = 1;
    }
    if (ret == -1) {
        const int err = errno;
        DBG_ERROR("ERROR: write error %d - %s\n", err, strerror(err));
        if (!failed) {
            LOG(ERROR, "write error %d - %s\n", err, strerror(err));
            failed = 1;
        }
        light_status = -1;
    }
    close(fd);
    return light_status;
}

//---------------------------------------------------------
static int heartbeat_led_status(heartbeat_t *hb)
{

    static int failed = 0;
    DBG_VERBOSE2("pin value file: '%s'\n", hb->gpio_pin_value_fname);
    const int fd = open(hb->gpio_pin_value_fname, O_RDONLY);
    if (fd == -1) {
        DBG_TRACE("ERROR: can't open gpio subsystem %s - %s\n", hb->gpio_pin_value_fname, strerror(errno));
        if (!failed) {
            LOG(ERROR, "can't open gpio subsystem %s - %s\n", hb->gpio_pin_value_fname, strerror(errno));
            failed = 1;
        }
        return -1;
    }
    DBG_VERBOSE2("[tid:%08lX] --- pin value fd: %d\n", pthread_self(), fd);

    char buf[8] = {0};
    if (read(fd, buf, sizeof(buf) - 1) == -1) {
        const int err = errno;
        DBG_VERBOSE2("ERROR: can't read pin-%d status - %s\n", HEARTBEAT_PIN, strerror(err));
        if (!failed) {
            LOG(ERROR, "can't read pin-%d status - %s\n", HEARTBEAT_PIN, strerror(err));
            failed = 1;
        }
        close(fd);
        return -1;
    }
    close(fd);

    char *p = strpbrk(buf, "\r\n");
    if (p) {
        *p = '\0';
    }

    if (strncmp(buf, "1", 1) == 0) {
        return 1;
    }
    if (strncmp(buf, "0", 1) == 0) {
        return 0;
    }
    return -1;
}

//---------------------------------------------------------
static int heartbeat_worker(void *arg)
{
    DBG_DEBUG("[Heartbeat] started\n");
    heartbeat_t *heartbeat = arg;

    if (!export_gpio_led(heartbeat, EXPORT)) {
        export_gpio_led(heartbeat, UNEXPORT);
        return 1;
    }

    struct timespec next_beat;
    clock_gettime(CLOCK_MONOTONIC, &next_beat);

    if (heartbeat_led_status(&m_heartbeat) != 0) {
        heartbeat_led_toggle(&m_heartbeat);
    }

    while (true) {
        heartbeat_led_toggle(heartbeat);
        if (thr_sleep_absolute(heartbeat, &next_beat, DELAY_FLASH)) {
            break;
        }

        heartbeat_led_toggle(heartbeat);
        if (thr_sleep_absolute(heartbeat, &next_beat, DELAY_BETWEEN)) {
            break;
        }

        heartbeat_led_toggle(heartbeat);
        if (thr_sleep_absolute(heartbeat, &next_beat, DELAY_FLASH)) {
            break;
        }

        heartbeat_led_toggle(heartbeat);
        if (thr_sleep_absolute(heartbeat, &next_beat, DELAY_PAUSE)) {
            break;
        }
    }

    export_gpio_led(heartbeat, UNEXPORT);
    DBG_TRACE("[Heartbeat] finished\n");
    return 0;
}

//---------------------------------------------------------
void heartbeat_thread_stop(void)
{
    if (!m_heartbeat.running) {
        return;
    }

    pthread_mutex_lock(&m_heartbeat.mutex);
    m_heartbeat.shuttingdown = true;
    pthread_cond_signal(&m_heartbeat.cond);
    pthread_mutex_unlock(&m_heartbeat.mutex);

    const int rc = thrd_join(m_heartbeat.thread, NULL);
    if (rc != thrd_success) {
        DBG_ERROR("[Heartbeat] thrd_join failed (rc: %d)\n", rc);
    }

    pthread_cond_destroy(&m_heartbeat.cond);
    pthread_condattr_destroy(&m_heartbeat.condattr);
    pthread_mutex_destroy(&m_heartbeat.mutex);

    m_heartbeat.running = false;
}

//---------------------------------------------------------
void heartbeat_mulfunction_led(void)
{
    heartbeat_thread_stop();

    if (!export_gpio_led(&m_heartbeat, EXPORT)) {
        export_gpio_led(&m_heartbeat, UNEXPORT);
        return;
    }

    if (heartbeat_led_status(&m_heartbeat) != 1) {
        const int light_status = heartbeat_led_toggle(&m_heartbeat);
        if (light_status == 1) {
            DBG_FATAL("[Heartbeat] MALFUNCTION LED ACTIVATED\n");
        } else if (light_status == -11) {
            DBG_FATAL("[Heartbeat] CAN'T ACTIVATE MALFUNCTION LED\n");
        }
    }

    const int light_status = heartbeat_led_toggle(&m_heartbeat);
    if (light_status != 1) {
        heartbeat_led_toggle(&m_heartbeat);
    }
}

//---------------------------------------------------------
bool heartbeat_run(void)
{
    if (m_heartbeat.running) {
        return true;
    }

    m_heartbeat.shuttingdown = false;

    if (pthread_mutex_init(&m_heartbeat.mutex, NULL) != 0) {
        DBG_ERROR("[Heartbeat] pthread_mutex_init failed\n");
        return false;
    }

    if (pthread_condattr_init(&m_heartbeat.condattr) != 0) {
        DBG_ERROR("[Heartbeat] pthread_condattr_init failed\n");
        pthread_mutex_destroy(&m_heartbeat.mutex);
        return false;
    }

    if (pthread_condattr_setclock(&m_heartbeat.condattr, CLOCK_MONOTONIC) != 0 ||
        pthread_cond_init(&m_heartbeat.cond, &m_heartbeat.condattr) != 0) {
        DBG_ERROR("[Heartbeat] pthread_cond_init failed\n");
        pthread_condattr_destroy(&m_heartbeat.condattr);
        pthread_mutex_destroy(&m_heartbeat.mutex);
        return false;
    }

    const int rc = thrd_create(&m_heartbeat.thread, heartbeat_worker, &m_heartbeat);
    if (rc != thrd_success) {
        DBG_ERROR("[Heartbeat] thrd_create failed (rc: %d)\n", rc);
        pthread_cond_destroy(&m_heartbeat.cond);
        pthread_condattr_destroy(&m_heartbeat.condattr);
        pthread_mutex_destroy(&m_heartbeat.mutex);
        return false;
    }

    m_heartbeat.running = true;
    DBG_DEBUG("OK [Heartbeat]\n");
    return true;
}
