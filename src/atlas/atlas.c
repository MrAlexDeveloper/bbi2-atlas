/**
  \file   atlas.c
  \author Aleksey Lekhtin
  \brief  Работа с Atlas
*/

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/param.h>
#include <unistd.h>

#include "atlas.h"
#include "adc_ctx.h"
#include "atlas_packet.h"
#include "atlas_socket.h"
#include "cfg.h"
#include "dbg.h"
#include "log.h"
#include "sig.h"
#include "wits.h"

//-----------------------------------------------------------
static atlas_t m_atlas = {
        .npnts = 500,
        .packet.nbytes = 0,
        .packet.bytes = NULL,
        .telemetry_fd = -1,
        .telemetry_target_path = NULL,
        .telemetry_tmp_path = NULL,
        .telemetry_fname = "telemetry-atlas.txt",
        .data.press1 = {
                .name = "Давление_№1_(ср)",
                .chart_name = "Давление_№1_(PS1)",
                .chnum = 1,
        },
        .data.press2 = {
                .name = "Давление_№2_(ср)",
                .chart_name = "Давление_№2_(PS2)",
                .chnum = -1,
        },
        .data.hkld = {
                .name = "Вес_(HKLD)",
                .chart_name = "Вес_(HKLD)",
                .chnum = 2,
        },
        .data.enc1_name = "Энкодер_№1",
        .data.enc2_name = "Энкодер_№2",
        .data.bpos_name = "Высота_блока_(BPOS)",

};

//-----------------------------------------------------------
atlas_t *atlas(void)
{
    return &m_atlas;
}

//-----------------------------------------------------------
static void get_hookload(void)
{
    if (!m_atlas.data.hkld.values) {
        return;
    }
    m_atlas.data.HKLD24bit = m_atlas.data.hkld.avrg;
    if (m_atlas.data.HKLD24bit < 0) {
        m_atlas.data.HKLD24bit = 0;
    }
    m_atlas.data.HKLD16bit = (int16_t) ((uint32_t) m_atlas.data.HKLD24bit >> 8u);
}

//-----------------------------------------------------------
static void get_encoders(void)
{
    m_atlas.data.encoder1 = adc_ctx()->enc1;
    m_atlas.data.encoder2 = adc_ctx()->enc2;
}

//-----------------------------------------------------------
static void get_pressure(void)
{
    int idx;
    int chnum = m_atlas.data.press1.chnum;
    if (chnum > 0) {
        idx = chnum - 1;
        m_atlas.data.press1.values = adc_ctx()->ch[idx].values;
        m_atlas.data.press1.avrg = adc_ctx()->ch[idx].avrg;
        m_atlas.data.press1.volt_avrg = adc_ctx()->ch[idx].volt_avrg;
        m_atlas.data.press1.npnts = adc_ctx()->npnts;
    }

    chnum = m_atlas.data.press2.chnum;
    if (chnum > 0) {
        idx = chnum - 1;
        m_atlas.data.press2.values = adc_ctx()->ch[idx].values;
        m_atlas.data.press2.avrg = adc_ctx()->ch[idx].avrg;
        m_atlas.data.press2.volt_avrg = adc_ctx()->ch[idx].volt_avrg;
        m_atlas.data.press2.npnts = adc_ctx()->npnts;
    }

    chnum = m_atlas.data.hkld.chnum;
    if (chnum > 0) {
        idx = chnum - 1;
        m_atlas.data.hkld.values = adc_ctx()->ch[idx].values;
        m_atlas.data.hkld.avrg = adc_ctx()->ch[idx].avrg;
        m_atlas.data.hkld.volt_avrg = adc_ctx()->ch[idx].volt_avrg;
        m_atlas.data.hkld.npnts = adc_ctx()->npnts;
    }

    m_atlas.data.npnts = adc_ctx()->npnts;
}

#if 0
//-----------------------------------------------------------
static void reset_atlas_data(void)
{
    m_atlas.data.press1.values = NULL;
    m_atlas.data.press1.avrg = 0;
    m_atlas.data.press1.volt_avrg = 0;

    m_atlas.data.press2.values = NULL;
    m_atlas.data.press2.avrg = 0;
    m_atlas.data.press2.volt_avrg = 0;

    m_atlas.data.hkld.values = NULL;
    m_atlas.data.hkld.avrg = 0;
    m_atlas.data.hkld.volt_avrg = 0;
}
#endif

//---------------------------------------------------------
static const char *channel_name(const int chnum)
{
    // ch: [1..4]
    const char *name = NULL;
    if (chnum == m_atlas.data.press1.chnum) {
        name = "ps1";
    } else if (chnum == m_atlas.data.press2.chnum) {
        name = "ps2";
    } else if (chnum == m_atlas.data.hkld.chnum) {
        name = "hkld";
    }

    if (name == NULL) {
        if (chnum == 1) {
            name = "ch1";
        } else if (chnum == 2) {
            name = "ch2";
        } else if (chnum == 3) {
            name = "ch3";
        } else if (chnum == 4) {
            name = "ch4";
        } else {
            name = "chX";
        }
    }

    return name;
}

//---------------------------------------------------------
static bool open_telemetry(void)
{
    static bool telemetry_file_ok = true;

    if (!telemetry_file_ok) {
        return false;
    }

    if (m_atlas.telemetry_target_path == NULL) {
        const int num_target = snprintf(NULL, 0, "%s/%s", cfg()->telemetry_dir, m_atlas.telemetry_fname);
        const int num_tmp = snprintf(NULL, 0, "%s/.%s.tmp", cfg()->telemetry_dir, m_atlas.telemetry_fname);
        if (num_target <= 0 || num_tmp <= 0) {
            telemetry_file_ok = false;
            return false;
        }

        const size_t sz_target = (size_t) num_target + 1;
        const size_t sz_tmp = (size_t) num_tmp + 1;

        m_atlas.telemetry_target_path = malloc(sz_target);
        m_atlas.telemetry_tmp_path = malloc(sz_tmp);
        if (m_atlas.telemetry_target_path == NULL || m_atlas.telemetry_tmp_path == NULL) {
            free(m_atlas.telemetry_target_path);
            m_atlas.telemetry_target_path = NULL;
            free(m_atlas.telemetry_tmp_path);
            m_atlas.telemetry_tmp_path = NULL;
            telemetry_file_ok = false;
            DBG_ERROR("malloc() failed for telemetry paths\n");
            return false;
        }

        snprintf(m_atlas.telemetry_target_path, sz_target, "%s/%s", cfg()->telemetry_dir, m_atlas.telemetry_fname);
        snprintf(m_atlas.telemetry_tmp_path, sz_tmp, "%s/.%s.tmp", cfg()->telemetry_dir, m_atlas.telemetry_fname);
    }

    if (m_atlas.telemetry_fd >= 0) {
        return true;
    }

    m_atlas.telemetry_fd = open(m_atlas.telemetry_tmp_path, O_CREAT | O_TRUNC | O_WRONLY, 0644);
    if (m_atlas.telemetry_fd == -1) {
        telemetry_file_ok = false;
        LOG(INFO, "can't create telemetry file '%s'\n", m_atlas.telemetry_tmp_path);
        DBG_WARNING("WARNING: can't create telemetry file '%s' - SKIP - (%d) %s\n",
                    m_atlas.telemetry_tmp_path, errno, strerror(errno));
        return false;
    }

    return true;
}

//---------------------------------------------------------
void close_telemetry(void)
{
    if (m_atlas.telemetry_fd >= 0) {
        close(m_atlas.telemetry_fd);
        m_atlas.telemetry_fd = -1;
    }

    free(m_atlas.telemetry_target_path);
    m_atlas.telemetry_target_path = NULL;

    free(m_atlas.telemetry_tmp_path);
    m_atlas.telemetry_tmp_path = NULL;
}

//---------------------------------------------------------
void write_telemetry(void)
{
    if (signal_got_stop()) {
        return;
    }

    if (!open_telemetry()) {
        return;
    }

    static char buf[1024 * 32];
    size_t offset = 0;
    int written;

    for (int chnum = 1; chnum <= 4; chnum++) {
        if (offset >= sizeof(buf)) {
            break;
        }

        const char *ch_name = channel_name(chnum);
        written = snprintf(buf + offset, sizeof(buf) - offset, "%s: ", ch_name);
        if (written < 0 || (size_t) written >= sizeof(buf) - offset) {
            break;
        }
        offset += (size_t) written;

        const atlas_data_value_t *data = NULL;
        if (chnum == m_atlas.data.press1.chnum) {
            data = &m_atlas.data.press1;
        } else if (chnum == m_atlas.data.press2.chnum) {
            data = &m_atlas.data.press2;
        } else if (chnum == m_atlas.data.hkld.chnum) {
            data = &m_atlas.data.hkld;
        }
        if (!data || !data->values) {
            written = snprintf(buf + offset, sizeof(buf) - offset, "%s", "\n");
            if (written < 0 || (size_t) written >= sizeof(buf) - offset) {
                break;
            }
            offset += (size_t) written;
            continue;
        }

        for (uint16_t n = 0; n < m_atlas.npnts; ++n) {
            written = snprintf(buf + offset, sizeof(buf) - offset, "%" PRId32 " ", data->values[n]);
            if (written < 0 || (size_t) written >= sizeof(buf) - offset) {
                break;
            }
            offset += (size_t) written;
        }
        if (offset + 1 < sizeof(buf)) {
            buf[offset++] = '\n';
        }

        written = snprintf(buf + offset, sizeof(buf) - offset,
                           "%s_avg: %06X num\n"
                           "%s_avg_v: %.6f V\n",
                           ch_name, data->avrg,
                           ch_name, data->volt_avrg);
        if (written < 0 || (size_t) written >= sizeof(buf) - offset) {
            break;
        }
        offset += (size_t) written;
    }

    written = snprintf(buf + offset, sizeof(buf) - offset,
                       "enc1: %" PRId32 " cnt\n"
                       "enc2: %" PRId32 " cnt\n"
                       "proto_ver: %d\n"
                       "channels: %d\n"
                       "adc_ref: %0.2f v\n"
                       "adc_scale: %.16f v/bit\n",
                       adc_ctx()->enc1,
                       adc_ctx()->enc2,
                       cfg()->atlas_proto_ver,
                       cfg()->total_ps_sensors,
                       cfg()->esz7_dev.ref,
                       cfg()->esz7_dev.scale);
    if (written > 0 && (size_t) written < sizeof(buf) - offset) {
        offset += (size_t) written;
    }
#if 0
    written = snprintf(buf + offset, sizeof(buf) - offset,
                       "wits: %d %d\n"
                       "sentok: %d %d\n",
                       wits()->send_ok,
                       wits()->send_error,
                       m_atlas.send_ok,
                       m_atlas.send_error);
    if (written > 0 && (size_t) written < sizeof(buf) - offset) {
        offset += (size_t) written;
    }
#endif

#if 0
    for (size_t i = 0; i < m_atlas.host_total; ++i) {
        if (offset >= sizeof(buf)) {
            break;
        }
        if (m_atlas.host[i].name[0] != 0) {
            written = snprintf(buf + offset, sizeof(buf) - offset,
                               "sendto%zu: %s;%u;%s;%u;%s\n",
                               i + 1,
                               m_atlas.host[i].name,
                               m_atlas.host[i].port1,
                               m_atlas.host[i].status1,
                               m_atlas.host[i].port2,
                               m_atlas.host[i].status2);
        } else {
            written = snprintf(buf + offset, sizeof(buf) - offset, "sendto%zu: ;;;;\n", i + 1);
        }
        if (written > 0 && (size_t) written < sizeof(buf) - offset) {
            offset += (size_t) written;
        }
    }
#endif

    size_t total_written = 0;
    bool write_ok = true;
    while (total_written < offset) {
        const ssize_t num = write(m_atlas.telemetry_fd, buf + total_written, offset - total_written);
        if (num == -1) {
            if (errno == EINTR) {
                continue;
            }
            DBG_ERROR("write() failed: (%d) %s\n", errno, strerror(errno));
            write_ok = false;
            break;
        }
        total_written += (size_t) num;
    }

    close(m_atlas.telemetry_fd);
    m_atlas.telemetry_fd = -1;

    if (write_ok) {
        if (rename(m_atlas.telemetry_tmp_path, m_atlas.telemetry_target_path) == -1) {
            DBG_ERROR("rename() failed: (%d) %s\n", errno, strerror(errno));
        }
    }
}

//---------------------------------------------------------
void atlas_data_send(void)
{
    atlas_make_binary_packet();

    DBG_DEBUG(">>> Atlas packet #%-2d - %u ms (size: %d)\n",
              m_atlas.packet.rtp.fixed_part.seqnum,
              m_atlas.packet.rtp.fixed_part.timerange,
              m_atlas.packet.nbytes);

    atlas_socket_send();
}

//-----------------------------------------------------------
void atlas_process_adc_frame(void)
{
    get_pressure();
    get_encoders();
    get_hookload();

    atlas_data_send();
    wits_send_data();
    write_telemetry();
    //reset_atlas_data();
}

//-----------------------------------------------------------
void atlas_close(void)
{
    DBG_TRACE("+\n");
    atlas_socket_close();
    atlas_packet_free();
    close_telemetry();
}

//-----------------------------------------------------------
bool atlas_init(void)
{
    m_atlas.host_total = sizeof(m_atlas.host) / sizeof(m_atlas.host[0]);
    const host_t *cfg_hosts = cfg()->atlas_host;
    for (size_t i = 0; i < m_atlas.host_total; i++) {
        memcpy(&m_atlas.host[i], &cfg_hosts[i], sizeof(m_atlas.host[0]));
        m_atlas.host[i].sock1.fd = INVALID_SOCKET;
        m_atlas.host[i].sock2.fd = INVALID_SOCKET;
    }

    strncpy(m_atlas.serno, cfg()->serno, sizeof(m_atlas.serno) - 1);

    m_atlas.data.press1.chnum = MIN(cfg()->press1_chnum, 4);
    m_atlas.data.press2.chnum = MIN(cfg()->press2_chnum, 4);
    m_atlas.data.hkld.chnum = MIN(cfg()->hkld_chnum, 4);

    if (!atlas_packet_init()) {
        return false;
    }
    if (!atlas_open_udp_socket()) {
        return false;
    }

    DBG_INFO("started\n");
    return true;
}
