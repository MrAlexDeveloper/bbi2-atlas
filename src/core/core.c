/**
  \file   core.c
  \brief  Processing ADC and encoder events (epoll)
*/

#include <errno.h>
#include <string.h>
#include <sys/epoll.h>

#include "adc_epoll.h"
#include "atlas.h"
#include "cfg.h"
#include "core.h"
#include "dbg.h"
#include "epoll_t.h"
#include "esz7.h"
#include "esz7_dev.h"
#include "esz7_dev_enc.h"
#include "log.h"
#include "sram.h"
#include "wits.h"

static core_t m_core = {
        .initialized = false,
        .npnts = MAX_NPNTS,
        .cur_bundle = -1,
        .data.max_npnts = MAX_NPNTS,
};

//---------------------------------------------------------
core_t *core(void)
{
    return &m_core;
}

//---------------------------------------------------------
static void bram_read_u64(uint64_t *restrict dst, const volatile uint64_t *restrict src, const size_t count)
{
    const volatile uint32_t *restrict s32 = (const volatile uint32_t *) src;
    uint32_t *restrict d32 = (uint32_t *) dst;

    for (size_t i = 0; i < count; i++) {
        d32[2 * i] = s32[2 * i];
        d32[2 * i + 1] = s32[2 * i + 1];
    }
}

//---------------------------------------------------------
static int32_t decode_adc_word(const uint64_t v, const int32_t last_valid)
{
    if (((uint32_t) v & 0x00FFFFFFU) != 0x00065512U) {
        return last_valid;
    }
    int32_t val = ((int32_t) __builtin_bswap32((uint32_t) (v >> 32U))) >> 8;
    if (!cfg()->use_negative && val < 0) {
        val = 0;
    }
    return val;
}

//---------------------------------------------------------
static void read_data_from_bram(const int channel, const int bundle_num)
{
    const int ch = channel - 1;
    const uint16_t npnts = m_core.npnts;
    if (npnts == 0 || npnts > SRAM_MAX_RECS) {
        return;
    }

    uint64_t local_recs[SRAM_MAX_RECS] __attribute__((aligned(8)));
    const volatile uint64_t *restrict bram_src =
            (const volatile uint64_t *) sram_mem(channel)->bundle[bundle_num].recs;

    bram_read_u64(local_recs, bram_src, npnts);

    points_t *restrict pnts = &m_core.data.values[ch];
    int32_t *restrict dst = pnts->points;
    pnts->R = dst;

    int32_t last_valid = pnts->last_valid;
    int64_t sum = 0;

    // Расчет сдвига для 1-го канала при заданной задержке dpt_delay
    uint16_t shifts = 0;
    const bool delay_active = (channel == 1 && cfg()->dpt_delay > 0);
    if (delay_active) {
        const uint16_t dt_ms = 1000 / npnts;
        if (dt_ms > 0) {
            shifts = (uint16_t) (cfg()->dpt_delay / dt_ms);
            if (shifts >= npnts) {
                shifts = npnts - 1;
            }
        }
    }

    if (shifts > 0 && pnts->has_prev) {
        const size_t prev_offset = npnts - shifts;
        for (size_t i = 0; i < shifts; i++) {
            dst[i] = pnts->prev[prev_offset + i];
            sum += dst[i];
        }

        const size_t curr_len = npnts - shifts;
        for (size_t i = 0; i < curr_len; i++) {
            last_valid = decode_adc_word(local_recs[i], last_valid);
            dst[shifts + i] = last_valid;
            sum += last_valid;
        }

        memcpy(pnts->prev, &dst[shifts], curr_len * sizeof(int32_t));
        for (size_t i = curr_len; i < npnts; i++) {
            last_valid = decode_adc_word(local_recs[i], last_valid);
            pnts->prev[i] = last_valid;
        }
    } else {
        for (size_t i = 0; i < npnts; i++) {
            last_valid = decode_adc_word(local_recs[i], last_valid);
            dst[i] = last_valid;
            sum += last_valid;
        }
        if (delay_active) {
            memcpy(pnts->prev, dst, npnts * sizeof(int32_t));
        }
    }

    pnts->has_prev = delay_active;
    pnts->last_valid = last_valid;
    pnts->sum = sum;
    pnts->avrg = (int32_t) (sum / npnts);
    pnts->avrg_volt = (float) pnts->avrg * cfg()->esz7_dev.scale;
}

//---------------------------------------------------------
static void get_hookload(void)
{
    int idx = 1; // proto_ver == 0, total_channels == 2 -> ch1, ch2 (ps1, hkld)
    if (cfg()->total_channels == 3) {
        idx = 2; // proto_ver == 1, total_channels == 3 -> ch1, ch2, ch3 (ps1, ps2, hkld)
    } else if (cfg()->total_channels == 4) {
        idx = 3; // proto_ver == 2, total_channels == 4 -> ch1, ch2, ch3, ch4 (ps1, ps2, ch4, hkld)
    }

    m_core.data.HKLD24bit = m_core.data.values[idx].avrg;
    if (m_core.data.HKLD24bit < 0) {
        m_core.data.HKLD24bit = 0;
    }
    m_core.data.HKLD16bit = (int16_t) ((uint32_t) m_core.data.HKLD24bit >> 8u);
}

//---------------------------------------------------------
static void get_encoders_data(void)
{
    Encoders_t enc;
    esz7_get_encoders(&enc);
    m_core.data.encoder1 = enc.enc1;
    m_core.data.encoder2 = enc.enc2;
    DBG_TRACE("enc1: %d, enc2: %d\n", m_core.data.encoder1, m_core.data.encoder2);
}

//---------------------------------------------------------
static void on_adc_event(app_ctx_t *app, const struct epoll_event *event)
{
    const adc_epoll_file_t *file = event->data.ptr;
    const int ch = adc_epoll_find_event_file(file->fd);
    if (ch < 1) {
        return;
    }

    // sysfs_notify() routinely sets EPOLLPRI | EPOLLERR; we consider EPOLLHUP or a bare EPOLLERR to be an error.
    if ((event->events & EPOLLHUP) ||
        ((event->events & EPOLLERR) && !(event->events & EPOLLPRI))) {
        LOG(CRITICAL, "Fatal epoll event 0x%X on ADC channel %d (fd:%d)\n", event->events, ch, file->fd);
        DBG_ERROR("Fatal epoll event 0x%X on ADC channel %d (fd:%d)\n", event->events, ch, file->fd);
        app->running = false;
        return;
    }

    if (!adc_epoll_read_event_file(file)) {
        LOG(CRITICAL, "Failed to reset event on ADC channel %d\n", ch);
        app->running = false;
        return;
    }

    if (!m_core.initialized || !(event->events & EPOLLPRI)) {
        return;
    }

    const uint8_t ch_bit = (uint8_t) (1u << (ch - 1));
    const int bundle = sram_get_ready_bundle_num(ch);
    if (bundle >= 0) {
        if (m_core.cur_bundle != -1 && m_core.cur_bundle != bundle) {
            DBG_WARNING("Frame sync reset: expected bundle %d, got %d on ch %d\n",
                        m_core.cur_bundle, bundle, ch);
            m_core.got_channels = 0;
            m_core.cur_bundle = -1;
        }
        if (m_core.cur_bundle == -1) {
            m_core.cur_bundle = (int8_t) bundle;
        }

        read_data_from_bram(ch, bundle);
        __sync_synchronize(); // ARM DMB: завершаем чтение BRAM до сброса флага
        sram_clear_bundle_ready(ch, bundle);
        m_core.got_channels |= ch_bit;
    }

    if (m_core.got_channels == 0x0F) {
        m_core.got_channels = 0;
        m_core.cur_bundle = -1;

        get_encoders_data();
        get_hookload();

        atlas_data_send();
        wits_send_data();
        write_telemetry();
    }
}

//---------------------------------------------------------
void core_close(const int epoll_fd)
{
    if (epoll_fd >= 0) {
        for (size_t i = 0; i < adc_epoll_size(); i++) {
            if (adc_epoll()->file[i].fd >= 0) {
                epoll_ctl(epoll_fd, EPOLL_CTL_DEL, adc_epoll()->file[i].fd, NULL);
            }
        }
    }
    esz7_adc_stop();
    adc_epoll_close();
    esz7_close();
    m_core.initialized = false;
}

//---------------------------------------------------------
bool core_init(const int epoll_fd)
{
    m_core.npnts = MAX_NPNTS;
    m_core.got_channels = 0;
    m_core.cur_bundle = -1;

    for (int i = 0; i < 4; i++) {
        m_core.data.values[i].channel = i + 1;
        m_core.data.values[i].R = m_core.data.values[i].points;
        m_core.data.values[i].has_prev = false;
        m_core.data.values[i].last_valid = 0;
    }

    if (!adc_epoll_open()) {
        return false;
    }

    if (!esz7_open(m_core.npnts)) {
        adc_epoll_close();
        return false;
    }

    for (size_t i = 0; i < adc_epoll_size(); i++) {
        struct epoll_event ev = {
                .events = EPOLLPRI | EPOLLERR,
                .data.ptr = &adc_epoll()->file[i],
        };
        if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, adc_epoll()->file[i].fd, &ev) < 0) {
            LOG(ERROR, "epoll_ctl(ADD adc[%zu]) failed: %s\n", i, strerror(errno));
            core_close(epoll_fd);
            return false;
        }
        adc_epoll()->file[i].epol.on_event = on_adc_event;
    }

    if (!esz7_dev_adc_start()) {
        LOG(FATAL, "Can't start ESZ7 ADC autoscan\n");
        core_close(epoll_fd);
        return false;
    }

    m_core.initialized = true;
    DBG_INFO("Core ADC initialized (npnts=%u)\n", m_core.npnts);
    return true;
}
