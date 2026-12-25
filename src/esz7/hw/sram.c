/*!
  \file   sram.c
  \author Aleksey Lekhtin
  \date   Jul 15 2024
  \brief  The operations with memory which has ADC data
 */

#include <stdio.h>
#include <string.h>

#include "adc.h"
#include "dbg.h"
#include "esz7_dev_regs.h"
#include "sram.h"

#include "adc_ctx.h"

static volatile CtrlMem_t *CtrlMem = NULL;
static volatile StatMem_t *StatMem = NULL;
static volatile LenMem_t *Mem0Len = NULL;
static volatile LenMem_t *Mem1Len = NULL;

static sram_t m_sram = {
        .numChannels = sizeof(m_sram.mem) / sizeof(m_sram.mem[0]),
        .max_recs = SRAM_MAX_RECS,
        .mem_size = sizeof(sram_mem_t),
        .addr = {
                SRAM_ADDR0,
                SRAM_ADDR1,
                SRAM_ADDR2,
                SRAM_ADDR3,
        },
        .next_bundle = {0, 0, 0, 0},
};

//---------------------------------------------------------
sram_t *sram(void)
{
    return &m_sram;
}

//---------------------------------------------------------
int sram_total_channels(void)
{
    return m_sram.numChannels;
}

//---------------------------------------------------------
int sram_mem_size(void)
{
    return m_sram.mem_size;
}

//---------------------------------------------------------
static void sram_write_ctrl_reg(const CtrlMem_t *ctrl)
{
    __sync_synchronize();
    CtrlMem->raw = ctrl->raw;
    __sync_synchronize();
}

//---------------------------------------------------------
uint32_t sram_addr(const int channel)
{
    // channel: [1..4]
    return m_sram.addr[channel - 1];
}

//---------------------------------------------------------
sram_mem_t *sram_mem(const int channel)
{
    // channel: [1..4]
    return m_sram.mem[channel - 1];
}

//---------------------------------------------------------
void sram_mem_clear(void)
{
    const size_t words64 = sizeof(sram_mem_t) / sizeof(uint64_t);
    for (int i = 0; i < sram_total_channels(); i++) {
        volatile uint64_t *dst = (volatile uint64_t *) m_sram.mem[i];
        if (!dst) {
            continue;
        }
        DBG_TRACE("clear mem::%p of %zu (0x%zX) bytes\n", (void *)dst, sizeof(sram_mem_t), sizeof(sram_mem_t));
        for (size_t w = 0; w < words64; w++) {
            dst[w] = 0ULL;
        }
    }
    __sync_synchronize();
}

//---------------------------------------------------------
void sram_clear_reg_addr(void)
{
    CtrlMem = NULL;
    StatMem = NULL;
    Mem0Len = NULL;
    Mem1Len = NULL;

    m_sram.mem[0] = NULL;
    m_sram.mem[1] = NULL;
    m_sram.mem[2] = NULL;
    m_sram.mem[3] = NULL;
}

//---------------------------------------------------------
void sram_setup_reg_addr(const mem_cfg_t *mem)
{
    CtrlMem = (volatile CtrlMem_t *) ((uint8_t *) mem->reg_mem_map + SRAM_ADCDEV_ADDR);
    StatMem = (volatile StatMem_t *) ((uint8_t *) mem->reg_mem_map + SRAM_STATREG_ADDR);
    Mem0Len = (volatile LenMem_t *) ((uint8_t *) mem->reg_mem_map + SRAM_BUFLEN0_ADDR);
    Mem1Len = (volatile LenMem_t *) ((uint8_t *) mem->reg_mem_map + SRAM_BUFLEN1_ADDR);

    m_sram.mem[0] = (sram_mem_t *) mem->sram_map[0];
    m_sram.mem[1] = (sram_mem_t *) mem->sram_map[1];
    m_sram.mem[2] = (sram_mem_t *) mem->sram_map[2];
    m_sram.mem[3] = (sram_mem_t *) mem->sram_map[3];
    DBG_TRACE("SRAM Control:    %p (0x%02x)\n", (void *)CtrlMem, SRAM_ADCDEV_ADDR);
    DBG_TRACE("SRAM Status:     %p (0x%02x)\n", (void *)StatMem, SRAM_STATREG_ADDR);
    DBG_TRACE("SRAM memory:     %p %p %p %p\n",
              (void *)m_sram.mem[0], (void *)m_sram.mem[1], (void *)m_sram.mem[2], (void *)m_sram.mem[3]);
}

//---------------------------------------------------------
void sram_status_get_status(SramStat_t *sram_stat)
{
    if (!sram_stat || !StatMem || !Mem0Len || !Mem1Len) {
        return;
    }

    __sync_synchronize();
    memset(sram_stat, 0, sizeof(*sram_stat));
    sram_stat->stat.raw = StatMem->raw; // Одиночная 32-битная инструкция LDR

    LenMem_t len0, len1;
    len0.raw = Mem0Len->raw; // Одиночная 32-битная инструкция LDR
    len1.raw = Mem1Len->raw; // Одиночная 32-битная инструкция LDR

    sram_stat->BufLen0 = len0.GivenBufLenEven;
    sram_stat->BufLen1 = len0.GivenBufLenOdd;
    sram_stat->BufLen2 = len1.GivenBufLenEven;
    sram_stat->BufLen3 = len1.GivenBufLenOdd;
}

//---------------------------------------------------------
int sram_status_get_len(const int channel, const SramStat_t *sram_stat)
{
    if (channel == 1) {
        return sram_stat->BufLen0;
    }
    if (channel == 2) {
        return sram_stat->BufLen1;
    }
    if (channel == 3) {
        return sram_stat->BufLen2;
    }
    if (channel == 4) {
        return sram_stat->BufLen3;
    }
    return 0;
}

//---------------------------------------------------------
int sram_status_get_memEn(const int channel, const SramStat_t *sram_stat)
{
    if (channel == 1) {
        return sram_stat->stat.MemEn0;
    }
    if (channel == 2) {
        return sram_stat->stat.MemEn1;
    }
    if (channel == 3) {
        return sram_stat->stat.MemEn2;
    }
    if (channel == 4) {
        return sram_stat->stat.MemEn3;
    }
    return 0;
}

//---------------------------------------------------------
int sram_status_get_bundle_ready(const int channel, const SramStat_t *sram_stat)
{
    if (channel == 1) {
        if (sram_stat->stat.Bundl0Rdy0)
            return 0;
        if (sram_stat->stat.Bundl1Rdy0)
            return 1;
        return -1;
    }
    if (channel == 2) {
        if (sram_stat->stat.Bundl0Rdy1)
            return 0;
        if (sram_stat->stat.Bundl1Rdy1)
            return 1;
        return -1;
    }
    if (channel == 3) {
        if (sram_stat->stat.Bundl0Rdy2)
            return 0;
        if (sram_stat->stat.Bundl1Rdy2)
            return 1;
        return -1;
    }
    if (channel == 4) {
        if (sram_stat->stat.Bundl0Rdy3)
            return 0;
        if (sram_stat->stat.Bundl1Rdy3)
            return 1;
        return -1;
    }
    return -1;
}

//---------------------------------------------------------
void sram_init(const int length)
{
    sram_mem_clear();
    memset(m_sram.next_bundle, 0, sizeof(m_sram.next_bundle));
    CtrlMem_t ctrl = {0};
    const uint32_t len = (length > 511) ? 511u : (uint32_t) length;
    for (int channel = 1; channel <= sram_total_channels(); channel++) {
        ctrl.Channel = channel_to_onehot(channel);
        ctrl.GvnLenBuf = len;
        ctrl.ClrRdy0 = 1;
        ctrl.ClrRdy1 = 1;
        DBG_TRACE("set sram-%d length: %u\n", channel, ctrl.GvnLenBuf);
        sram_write_ctrl_reg(&ctrl);
    }
    SramStat_t sram_stat;
    sram_status_get_status(&sram_stat);
    DBG_TRACE("sram status: %s\n", sram_print_status(&sram_stat));
}

//---------------------------------------------------------
int sram_get_ready_bundle_num(const int channel)
{
    // channel: 1..4
    if (channel < 1 || channel > 4) {
        return -1;
    }

    __sync_synchronize();
    const uint32_t raw = StatMem->raw; // 100% одиночная 32-битная инструкция LDR
    const uint32_t ch_bits = (raw >> ((channel - 1) * 3u)) & 0x3U;

    if (ch_bits & 0x1U) {
        return 0; // Bundle 0 ready
    }
    if (ch_bits & 0x2U) {
        return 1; // Bundle 1 ready
    }
    if (ch_bits == 0x3U) {
        // Готовы оба: отдаём тот, который был заполнен первым
        return m_sram.next_bundle[channel - 1];
    }
    return -1;
}

//---------------------------------------------------------
/// channel: 1..4
const Bundle_t *sram_get_ready_bundle(const int channel)
{
    const int num = sram_get_ready_bundle_num(channel);
    if (num == -1) {
        return NULL;
    }
    return &sram_mem(channel)->bundle[num];
}

//---------------------------------------------------------
void sram_clear_bundle_ready(const int channel, const int bundle_num)
{
    // channel: 1..4
    // bundle_num: 0, 1, -1
    if (channel >= 1 && channel <= 4) {
        if (bundle_num == 0) {
            m_sram.next_bundle[channel - 1] = 1;
        } else if (bundle_num == 1) {
            m_sram.next_bundle[channel - 1] = 0;
        } else {
            m_sram.next_bundle[channel - 1] = 0;
        }
    }

    CtrlMem_t ctrl = {0};
    ctrl.Channel = channel_to_onehot(channel);
    switch (bundle_num) {
        case 0:
            ctrl.ClrRdy0 = 1;
            ctrl.ClrRdy1 = 0;
            break;
        case 1:
            ctrl.ClrRdy0 = 0;
            ctrl.ClrRdy1 = 1;
            break;
        default: // for safe
            ctrl.ClrRdy0 = 1;
            ctrl.ClrRdy1 = 1;
            break;
    }
    DBG_VERBOSE("sram[%d]: ClrRdy0:%u, ClrRdy1:%u\n", channel - 1, ctrl.ClrRdy0, ctrl.ClrRdy1);
    sram_write_ctrl_reg(&ctrl);
}

//---------------------------------------------------------
const char *sram_print_status(const SramStat_t *stat)
{
    static char buf[128] = {0};
    snprintf(buf, sizeof(buf),
             "(Len-Enb-B0Rdy-B1Rdy) [0] %u-%u-%u-%u "
             "[1] %u-%u-%u-%u "
             "[2] %u-%u-%u-%u "
             "[3] %u-%u-%u-%u ",
             stat->BufLen0, stat->stat.MemEn0, stat->stat.Bundl0Rdy0, stat->stat.Bundl1Rdy0,
             stat->BufLen1, stat->stat.MemEn1, stat->stat.Bundl0Rdy1, stat->stat.Bundl1Rdy1,
             stat->BufLen2, stat->stat.MemEn2, stat->stat.Bundl0Rdy2, stat->stat.Bundl1Rdy2,
             stat->BufLen3, stat->stat.MemEn3, stat->stat.Bundl0Rdy3, stat->stat.Bundl1Rdy3);
    return buf;
}
