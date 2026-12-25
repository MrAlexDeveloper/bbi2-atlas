#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/stat.h>

#include "adc_ctx.h"
#include "adc_sysfs.h"
#include "atlas.h"
#include "dbg.h"
#include "epol.h"
#include "esz7_dev_enc.h"
#include "esz7.h"
#include "esz7_dev.h"
#include "log.h"
#include "sram.h"

//---------------------------------------------------------
static adc_ctx_t m_adc_ctx = {0};

//---------------------------------------------------------
adc_ctx_t *adc_ctx(void)
{
    return &m_adc_ctx;
}

//---------------------------------------------------------
// static float decode_sram_volt(const AdcRec_t *restrict recs, const uint32_t idx)
// {
//     uint64_t v = recs[idx].value;
//     if (((uint32_t)(v & 0xFFFFFFFFU) & 0x00FFFFFFU) != 0x00065512U) {
//         v = (idx > 0) ? recs[idx - 1].value : 0;
//     }
//
//     uint32_t raw24 = __builtin_bswap32((uint32_t)(v >> 32U)) >> 8U;
//     if (raw24 & 0x00800000U) {
//         raw24 |= 0xFF000000U; // Знаковое расширение для сохранения отрицательного шума
//     }
//     return (float)((int32_t)raw24) * ADC24_SCALE_VOLT;
// }

//---------------------------------------------------------
static void calculate_average(const int64_t sum, const size_t npnts, const bool allow_neg,
                              int32_t *restrict out_avrg, float *restrict out_volt_avrg)
{
    int32_t avrg = (int32_t) (sum / (int64_t) npnts);
    if (!allow_neg && avrg < 0) {
        avrg = 0;
    }
    *out_avrg = avrg;
    *out_volt_avrg = (float) avrg * esz7_dev_cfg()->scale;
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
    return ((int32_t) __builtin_bswap32((uint32_t) (v >> 32U))) >> 8;
}

//---------------------------------------------------------
static int64_t decode_channel_direct(const uint64_t *restrict raw_recs, int32_t *restrict dst,
                                     float *restrict volt, const size_t npnts,
                                     int32_t *restrict last_valid)
{
    int64_t sum = 0;
    int32_t valid = *last_valid;

    for (size_t i = 0; i < npnts; i++) {
        valid = decode_adc_word(raw_recs[i], valid);
        dst[i] = valid;
        volt[i] = (float) valid * esz7_dev_cfg()->scale;
        sum += valid;
    }

    *last_valid = valid;
    return sum;
}

//---------------------------------------------------------
static int64_t decode_channel_with_delay(adc_ctx_channel_t *restrict ch,
                                         const uint64_t *restrict local_recs,
                                         const uint16_t npnts,
                                         const uint8_t dpt_delay)
{
    uint16_t shifts = 0;
    const bool delay_active = (dpt_delay > 0);

    if (delay_active && npnts > 0) {
        const uint16_t num = 1000 / npnts; // 1000 ms
        const uint8_t dt_ms = (num > 32) ? 32 : (uint8_t) num;
        if (dt_ms > 0) {
            shifts = dpt_delay / dt_ms;
            if (shifts >= npnts) {
                shifts = npnts - 1;
            }
        }
    }

    int64_t sum = 0;
    const float scale = esz7_dev_cfg()->scale;

    if (shifts > 0 && ch->has_prev) {
        const size_t prev_offset = npnts - shifts;
        const size_t curr_len = npnts - shifts;

        for (size_t i = 0; i < shifts; i++) {
            const int32_t val = ch->prev[prev_offset + i];
            ch->values[i] = val;
            ch->volt[i] = (float) val * scale;
            sum += val;
        }

        int32_t last_valid = ch->last_valid;
        for (size_t i = 0; i < curr_len; i++) {
            const int32_t val = decode_adc_word(local_recs[i], last_valid);
            last_valid = val;

            ch->values[shifts + i] = val;
            ch->volt[shifts + i] = (float) val * scale;
            sum += val;
        }

        memcpy(ch->prev, &ch->values[shifts], curr_len * sizeof(int32_t));
        for (size_t i = curr_len; i < npnts; i++) {
            const int32_t val = decode_adc_word(local_recs[i], last_valid);
            last_valid = val;
            ch->prev[i] = val;
        }
        ch->last_valid = last_valid;
    } else {
        sum = decode_channel_direct(local_recs, ch->values, ch->volt, npnts, &ch->last_valid);
        if (delay_active) {
            memcpy(ch->prev, ch->values, npnts * sizeof(int32_t));
        }
    }

    ch->has_prev = delay_active;
    return sum;
}

//---------------------------------------------------------
static void read_data_from_esz7_dev(const int channel, const int bundle_num)
{
    // channel: [1..4]
    if (channel < 1 || channel > 4) {
        return;
    }

    Encoders_t enc;
    esz7_dev_get_encoders(&enc);
    m_adc_ctx.enc1 = enc.enc1;
    m_adc_ctx.enc2 = enc.enc2;

    const uint16_t npnts = m_adc_ctx.npnts;

    uint64_t local_recs[SRAM_MAX_RECS] __attribute__((aligned(8)));
    const volatile uint64_t *restrict bram_src =
            (const volatile uint64_t *) sram_mem(channel)->bundle[bundle_num].recs;
    bram_read_u64(local_recs, bram_src, npnts);

    adc_ctx_channel_t *restrict ch = &m_adc_ctx.ch[channel - 1];

    const int64_t sum = (channel == 1)
                            ? decode_channel_with_delay(ch, local_recs, npnts, m_adc_ctx.settings.dpt_delay)
                            : decode_channel_direct(local_recs, ch->values, ch->volt, npnts, &ch->last_valid);

    calculate_average(sum, npnts, m_adc_ctx.settings.use_negative, &ch->avrg, &ch->volt_avrg);

    DBG_TRACE("CH%d (%s): avrg: %d (0x%02X), %0.8f [V]\n",
              channel, ch->name ? ch->name : "?", ch->avrg, ch->avrg, ch->volt_avrg);
}

#if 0
static void read_data_from_esz7_dev(const int channel, const int bundle_num)
{
    // channel: [1..4]

    static Encoders_t enc;
    esz7_dev_get_encoders(&enc);
    m_adc_ctx.enc1 = enc.enc1;
    m_adc_ctx.enc2 = enc.enc2;

    const uint16_t npnts = m_adc_ctx.npnts;

    uint64_t local_recs[SRAM_MAX_RECS] __attribute__((aligned(8)));
    const volatile uint64_t *restrict bram_src =
            (const volatile uint64_t *) sram_mem(channel)->bundle[bundle_num].recs;

    bram_read_u64(local_recs, bram_src, npnts);

    const bool allow_negative = m_adc_ctx.settings.use_negative;

    // Channel 1: Pressure 1 (pumps) - with delay 'dpt_delay' for sync with the well
    if (channel == 1) {
        int32_t *restrict prev = m_adc_ctx.ch[0].prev;
        int32_t *restrict dst = m_adc_ctx.ch[0].values;
        float *restrict volt = m_adc_ctx.ch[0].volt;

        uint16_t shifts = 0;
        const bool delay_active = (m_adc_ctx.settings.dpt_delay > 0);

        if (delay_active) {
            const uint16_t num = 1000 / npnts;
            const uint8_t dt_ms = (num > 32) ? 32 : (uint8_t) num;
            if (dt_ms > 0) {
                shifts = m_adc_ctx.settings.dpt_delay / dt_ms;
                if (shifts >= npnts) {
                    shifts = npnts - 1;
                }
            }
        }

        int64_t sum = 0;

        if (shifts > 0 && m_adc_ctx.ch[0].has_prev) {
            const size_t prev_offset = npnts - shifts;

            for (size_t i = 0; i < shifts; i++) {
                const int32_t val = prev[prev_offset + i];
                dst[i] = val;
                volt[i] = (float) val * esz7_dev_cfg()->scale;
                sum += val;
            }

            const size_t curr_len = npnts - shifts;
            int32_t last_valid = m_adc_ctx.ch[0].last_valid;
            for (size_t i = 0; i < curr_len; i++) {
                const int32_t val = decode_adc_word(local_recs[i], last_valid);
                last_valid = val;

                dst[shifts + i] = val;
                volt[shifts + i] = (float) val * esz7_dev_cfg()->scale;
                sum += val;
            }

            memcpy(prev, &dst[shifts], curr_len * sizeof(int32_t));
            for (size_t i = curr_len; i < npnts; i++) {
                const int32_t val = decode_adc_word(local_recs[i], last_valid);
                last_valid = val;
                prev[i] = val;
            }
            m_adc_ctx.ch[0].last_valid = last_valid;

        } else {
            sum = decode_channel_direct(local_recs, dst, volt, npnts, &m_adc_ctx.ch[0].last_valid);
            if (delay_active) {
                memcpy(prev, dst, npnts * sizeof(int32_t));
            }
        }
        m_adc_ctx.ch[0].has_prev = delay_active;

        calculate_average(sum, npnts, allow_negative, &m_adc_ctx.ch[0].avrg, &m_adc_ctx.ch[0].volt_avrg);
        DBG_TRACE("CH%d (PS1): avrg: %d (0x%02X), %0.8f [V]\n", channel, m_adc_ctx.ch[0].avrg,
                  m_adc_ctx.ch[0].avrg, m_adc_ctx.ch[0].volt_avrg);
        return;
    }

    if (channel == 2) {
        const int64_t sum = decode_channel_direct(local_recs, m_adc_ctx.ch[1].values, m_adc_ctx.ch[1].volt,
                                                  npnts, &m_adc_ctx.ch[1].last_valid);
        calculate_average(sum, npnts, allow_negative, &m_adc_ctx.ch[1].avrg, &m_adc_ctx.ch[1].volt_avrg);
        DBG_TRACE("CH%d (PS2): avrg: %d (0x%02X), %0.8f [V]\n", channel, m_adc_ctx.ch[1].avrg,
                  m_adc_ctx.ch[1].avrg, m_adc_ctx.ch[1].volt_avrg);
        return;
    }

    if (channel == 3) {
        const int64_t sum = decode_channel_direct(local_recs, m_adc_ctx.ch[2].values, m_adc_ctx.ch[3].volt,
                                                  npnts, &m_adc_ctx.ch[2].last_valid);
        calculate_average(sum, npnts, allow_negative, &m_adc_ctx.ch[2].avrg, &m_adc_ctx.ch[3].volt_avrg);
        DBG_TRACE("CH%d (WGT): avrg: %d (0x%02X), %0.8f [V]\n", channel, m_adc_ctx.ch[2].avrg,
                  m_adc_ctx.ch[2].avrg, m_adc_ctx.ch[2].volt_avrg);
    }

    // channel 4
    if (channel == 4) {
        const int64_t sum = decode_channel_direct(local_recs, m_adc_ctx.ch[3].values, m_adc_ctx.ch[3].volt,
                                                  npnts, &m_adc_ctx.ch[3].last_valid);
        calculate_average(sum, npnts, allow_negative, &m_adc_ctx.ch[3].avrg, &m_adc_ctx.ch[3].volt_avrg);
        DBG_TRACE("CH%d (WGT): avrg: %d (0x%02X), %0.8f [V]\n", channel, m_adc_ctx.ch[3].avrg,
                  m_adc_ctx.ch[3].avrg, m_adc_ctx.ch[3].volt_avrg);
    }
}
#endif

//---------------------------------------------------------
void adc_ctx_set_encoder1(const int value)
{
    esz7_dev_set_encoder(ENCODER_BLOCKPOS, value);
}

//---------------------------------------------------------
void adc_ctx_set_encoder2(const int value)
{
    esz7_dev_set_encoder(ENCODER_HOOKLOAD, value);
}

//---------------------------------------------------------
void adc_ctx_handle_event(const struct epoll_event *event, void *arg)
{
    (void) arg;
    const adc_epoll_file_t *file = event->data.ptr;
    const int ch = adc_epoll_find_event_file(file->fd); // [1..4]
    if (ch < 1) {
        return; // there is not fd from ADC
    }

    // sysfs_notify() в ядре штатно выставляет EPOLLPRI | EPOLLERR.
    // Ошибкой считаем EPOLLHUP или чистый EPOLLERR без EPOLLPRI.
    if ((event->events & EPOLLHUP) ||
        ((event->events & EPOLLERR) && !(event->events & EPOLLPRI))) {
        DBG_ERROR("[ADC] Fatal epoll event 0x%X on channel %d (fd:%d)\n",
                  event->events, ch, file->fd);
        return;
    }

    if (!adc_epoll_read_event_file(file)) {
        DBG_ERROR("[ADC] Failed to reset event on channel %d (fd:%d)\n", ch, file->fd);
        return;
    }

    if (!m_adc_ctx.initialized || !(event->events & EPOLLPRI)) {
        return;
    }

    const uint8_t ch_mask = (uint8_t) (1u << (ch - 1));
    if (!(m_adc_ctx.adc_channels_mask & ch_mask)) {
        return;
    }

    const int bundle = sram_get_ready_bundle_num(ch);
    if (bundle >= 0) {
        if (m_adc_ctx.cur_bundle != -1 && m_adc_ctx.cur_bundle != bundle) {
            DBG_WARNING("[ADC] Frame sync reset: expected bundle %d, got %d on ch %d\n",
                        m_adc_ctx.cur_bundle, bundle, ch);
            m_adc_ctx.got_channels = 0;
            m_adc_ctx.cur_bundle = -1;
        }
        if (m_adc_ctx.cur_bundle == -1) {
            m_adc_ctx.cur_bundle = (int8_t) bundle;
        }

        read_data_from_esz7_dev(ch, bundle);
        __sync_synchronize(); // ARM DMB: гарантируем завершение чтения BRAM до сброса флага
        sram_clear_bundle_ready(ch, bundle);
        m_adc_ctx.got_channels |= ch_mask;
    }

    DBG_VERBOSE("ch:%02X, total mask: %02X - expected mask:%02X\n",
                ch_mask, m_adc_ctx.got_channels, m_adc_ctx.adc_channels_mask);

    if (m_adc_ctx.got_channels == m_adc_ctx.adc_channels_mask) {
        m_adc_ctx.got_channels = 0;
        m_adc_ctx.cur_bundle = -1;

        atlas_process_adc_frame();
        DBG_TRACE();
    }
}

//---------------------------------------------------------
void adc_ctx_epoll_deregistration(void)
{
    for (size_t i = 0; i < adc_epoll_size(); i++) {
        if (adc_epoll()->file[i].fd >= 0 &&
            (m_adc_ctx.adc_channels_mask & (1u << i))) {
            epoll_ctl(epoll_fd(), EPOLL_CTL_DEL, adc_epoll()->file[i].fd, NULL);
        }
    }
}

//---------------------------------------------------------
bool adc_ctx_epoll_registration(void)
{
    if (epoll_fd() >= 0) {
        for (size_t i = 0; i < adc_epoll()->size; i++) {
            if (!(m_adc_ctx.adc_channels_mask & (1u << i))) {
                continue;
            }

            struct epoll_event ev = (struct epoll_event){
                    .events = EPOLLPRI | EPOLLERR,
                    .data.ptr = &adc_epoll()->file[i],
            };
            if (epoll_ctl(epoll_fd(), EPOLL_CTL_ADD, adc_epoll()->file[i].fd, &ev) < 0) {
                LOG(ERROR, "[ADC] epoll_ctl(%d, EPOLL_CTL_ADD, adc[%zu]:%-2d) failed (%s)\n",
                    epoll_fd(), i, adc_epoll()->file[i].fd, strerror(errno));
                return false;
            }
            adc_epoll()->file[i].epol.on_event = adc_ctx_handle_event;
        }
    }
    return true;
}

//---------------------------------------------------------
void adc_ctx_close(void)
{
    esz7_adc_stop();
    adc_epoll_close();
    esz7_close();
    m_adc_ctx.initialized = false;
}

//---------------------------------------------------------
bool adc_ctx_init(void)
{
    m_adc_ctx.initialized = false;
    m_adc_ctx.cur_bundle = -1;
    m_adc_ctx.npnts = ADC_POINTS;
    m_adc_ctx.adc_channels_mask = 0x0F;
    m_adc_ctx.settings.use_negative = false;
    m_adc_ctx.ch[0].name = "CH1";
    m_adc_ctx.ch[1].name = "CH2";
    m_adc_ctx.ch[2].name = "CH3";
    m_adc_ctx.ch[3].name = "CH4";
    m_adc_ctx.cur_bundle = -1;
    for (int i = 0; i < 4; i++) {
        m_adc_ctx.ch[i].has_prev = false;
        m_adc_ctx.ch[i].last_valid = 0;
    }

    DBG_TRACE("[ADC] initializing esz7 device...\n");

    if (!adc_epoll_open()) {
        adc_ctx_close();
        return false;
    }

    if (!esz7_open(m_adc_ctx.npnts)) {
        adc_ctx_close();
        return false;
    }

    if (!esz7_adc_start_mask(0x0F)) {
        DBG_ERROR("[ADC] dev_start_adc(0x%02X) failed\n", m_adc_ctx.adc_channels_mask);
        adc_ctx_close();
        return false;
    }

    m_adc_ctx.initialized = true;
    DBG_INFO("OK [ADC] (adc channels mask: 0x%02X)\n", m_adc_ctx.adc_channels_mask);
    return true;
}
