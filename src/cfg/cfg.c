/**
  \file   cfg.c
  \author Aleksey Lekhtin
  \brief  Config variables
*/

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "adc.h"
#include "atlas.h"
#include "cfg.h"

#include <sys/param.h>

#include "dbg.h"
#include "log.h"
#include "utils.h"

static cfg_t m_cfg = {
        .decimal = DECIMAL_DOT,
        .locale = "en_US",
        .lang_cli = "en",
        .lang_srv = "en",
        .cmd_port = DEF_CMD_PORT,
        .dpt_delay = 0,
        .swap_channels12 = false,

        // --- ATLAS ---
        .serno = DEF_ATLAS_SERNO,
        .atlas_proto_ver = 0,
        .total_ps_sensors = 0,
        .press1_chnum = -1,
        .press2_chnum = -1,
        .hkld_chnum = -1,

        .esz7_dev.fpgafreq = 100000000,
        .esz7_dev.reg_mode0 = MODE0_DEF,
        .esz7_dev.reg_mode1 = MODE1_DEF,
        .esz7_dev.reg_mode3 = MODE3_DEF,
        .esz7_dev.reg_mode4 = MODE4_DEF,
        .esz7_dev.reg_ref = REF_DEF,
        .esz7_dev.scanperiod = 200000,
        .esz7_dev.ref = 2.5f,
        .esz7_dev.scale = 2.5f / (float) ((1u << 23u) - 1u),
};

//---------------------------------------------------------
cfg_t *cfg(void)
{
    return &m_cfg;
}

//---------------------------------------------------------
static void usage(char *av[])
{
    printf("Usage: %s [-h] [-v] [-t] [-d <1-5>]\n", basename(av[0]));
    printf(
            "    -t         - print configuration\n"
            "    -d 1       - general info to console\n"
            "    -d 2       - debug message to console\n"
            "    -d 3       - trace info to console (noisy)\n"
            "    -d [4..5]  - verbose output (very noisy)\n\n"
            );
    printf("see %s.cfg for settings\n\n", basename(av[0]));
}

//---------------------------------------------------------
void parse_help_options(int ac, char *av[])
{
    for (int i = 1; i < ac; ++i) {
        if (strcasecmp(av[i], "-v") == 0 ||
            strcasecmp(av[i], "--version") == 0 ||
            strcasecmp(av[i], "/v") == 0) {
            printf("%s\n", version());
            exit(0);
        }
        if (strcasecmp(av[i], "-h") == 0 ||
            strcasecmp(av[i], "--help") == 0 ||
            strcasecmp(av[i], "/?") == 0 ||
            strcasecmp(av[i], "?") == 0) {
            printf("\n%s\n", version());
            usage(av);
            exit(0);
        }
    }
}

//---------------------------------------------------------
bool parse_options(const int ac, char *av[])
{
    for (int i = 1; i < ac; ++i) {
        if (strncasecmp(av[i], "-d", 2) == 0) {
            if (strlen(av[i]) > 2) {
                debug_level = (int) strtol(av[i] + 2, NULL, 10);
                continue;
            }
            if ((i + 1) < ac && av[i + 1][0] != '-') {
                debug_level = (int) strtol(av[i + 1], NULL, 10);
                ++i;
            }
        } else if (strncasecmp(av[i], "-t", 2) == 0) {
            m_cfg.test_mode = PRINT_CFG;
        } else {
            const char *msg = "unknown argument";
            DBG_FATAL("\n%s: '%s'\n\n", msg, av[i]);
            LOG(FATAL, "%s: '%s'\n\n", msg, av[i]);
            return false;
        }
    }

    if (debug_level == 1) {
        debug_level = TRACE_LEVEL_INFO;
    } else if (debug_level == 2) {
        debug_level = TRACE_LEVEL_DEBUG;
    } else if (debug_level == 3) {
        debug_level = TRACE_LEVEL_TRACE;
    } else if (debug_level == 4) {
        debug_level = TRACE_LEVEL_VERBOSE;
    } else if (debug_level >= 5) {
        debug_level = TRACE_LEVEL_VERBOSE2;
    }

    return true;
}

//---------------------------------------------------------
void cfg_get_app_path(const int ac, char *av[])
{
    char *p = m_cfg.args;
    int remain = (int) sizeof(m_cfg.args) - 1;
    for (int i = 1; (i < ac) && (remain > 0); i++) {
        const int ln = snprintf(p, remain, "%s ", av[i]);
        p += ln;
        remain -= ln;
    }

    char buf[512];
    strncpy(buf, av[0], sizeof(buf) - 1);
    if (av[0][0] != '/') {
        const ssize_t len = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
        if (len != -1) {
            buf[len] = '\0';
        }
    }

    strncpy(m_cfg.appdir, dirname(buf), sizeof(m_cfg.appdir) - 2);
    strncpy(m_cfg.telemetry_dir, "/tmp", sizeof(m_cfg.telemetry_dir) - 2);

    strncpy(buf, av[0], sizeof(buf) - 1);
    strncpy(m_cfg.appname, basename(buf), sizeof(m_cfg.appname) - 1);
    p = strrchr(m_cfg.appname, '.');
    if (p) {
        *p = '\0';
    }
    //if (strcasecmp(m_cfg.appname, "bbi2-atlas") == 0 || strcasecmp(m_cfg.appname, "bbi2_atlas") == 0) {
    //    strncpy(m_cfg.appname, "atlas", sizeof(m_cfg.appname) - 1);
    //}

    snprintf(m_cfg.logfname, sizeof(m_cfg.logfname), "/var/log/%s.log", m_cfg.appname);
}

//---------------------------------------------------------
void cfg_check_defaults(void)
{
    if (m_cfg.cmd_port == 0) {
        m_cfg.cmd_port = DEF_CMD_PORT;
    }
    if (m_cfg.esz7_dev.fpgafreq == 0) {
        m_cfg.esz7_dev.fpgafreq = 100000000;
    }
    m_cfg.atlas_timeshift = 0;

    if (cfg()->total_ps_sensors == 1) {
        cfg()->atlas_proto_ver = 0;
    } else if (cfg()->total_ps_sensors == 2) {
        cfg()->atlas_proto_ver = 1;
    } else {
        m_cfg.press1_chnum = 1;
        cfg()->total_ps_sensors = 1;
        cfg()->atlas_proto_ver = 0;
    }

    if (debug_level < 0) {
        debug_level = 0;
    }
}

//---------------------------------------------------------
void cfg_print_configuration(void)
{
    if (debug_level == 0) {
        return;
    }

    DBG_DEBUG("cfg.dbg:               %d\n", debug_level);
    DBG_DEBUG("cfg.cmd_port:          %d\n", m_cfg.cmd_port);
    DBG_DEBUG("cfg.dpt_delay:         %d\n", m_cfg.dpt_delay);
    DBG_DEBUG("cfg.swap_channels12:   %d\n", (int)m_cfg.swap_channels12);
    DBG_DEBUG("cfg.fpgafreq:          %u\n", m_cfg.esz7_dev.fpgafreq);
    DBG_DEBUG("cfg.scanperiod:        %u\n", m_cfg.esz7_dev.scanperiod);
    DBG_DEBUG("cfg.ref:               %0.2f\n", m_cfg.esz7_dev.ref);
    DBG_DEBUG("cfg.scale:             %0.16f\n", m_cfg.esz7_dev.scale);
    DBG_DEBUG("cfg.use_negative:      %d\n", m_cfg.use_negative);
    DBG_DEBUG("telemetry dir:         %s/\n", m_cfg.telemetry_dir);
    DBG_DEBUG("cfg.proto_ver:         %d\n", m_cfg.proto_ver);
    DBG_DEBUG("cfg.press1_chnum:      %d\n", m_cfg.press1_chnum);
    DBG_DEBUG("cfg.press2_chnum:      %d\n", m_cfg.press2_chnum);
    DBG_DEBUG("cfg.hkld_chnum:        %d\n", m_cfg.hkld_chnum);
}

//---------------------------------------------------------
static void cfg_read_serial_number(void)
{
    const char *fname = DEF_ATLAS_SERNO_FNAME;
    const char *defserno = DEF_ATLAS_SERNO;
    char *sernostr = m_cfg.serno;
    const size_t sernostr_sz = sizeof(m_cfg.serno);

    int fd = open(fname, O_RDONLY, 0640);
    if (fd == -1) {
        strncpy(sernostr, defserno, sernostr_sz - 1);
        fd = open(fname, O_CREAT | O_WRONLY, 0640);
        if (fd == -1) {
            return;
        }
        write(fd, sernostr, strlen(sernostr));
        write(fd, "\n", 1);
        close(fd);
        return;
    }
    if (read(fd, sernostr, sernostr_sz - 1) <= 0) {
        strncpy(sernostr, defserno, sernostr_sz - 1);
        close(fd);
        return;
    }
    char *p = sernostr;
    while (*p) {
        if (ispunct(*p) || !isalnum(*p) || isblank(*p)) {
            memmove(p, p + 1, strlen(p));
            continue;
        }
        p++;
    }
    close(fd);
}

//---------------------------------------------------------
static void cfg_parse_params(char *text, void (*func)(const char *param, const char *str))
{
    char *available = text;
    while (available) {
        char *pline = (available == text) ? text : (available + 1);
        available = strchr(pline, '\n');
        if (available) {
            *available = '\0';
        }

        char *p = strchr(pline, '#');
        if (p) {
            *p = '\0';
        }
        alltrim(pline);

        char *param = pline;
        p = strchr(pline, '=');
        if (!p) {
            continue;
        }

        *p = '\0';
        char *str = p + 1;
        alltrim(param);
        alltrim(str);
        func(param, str);
    }
}

//---------------------------------------------------------
static void cfg_parse_work_status(const char *param, const char *str)
{
    if (strcasecmp(param, "dpt_delay") == 0) {
        errno = 0;
        const int val = (int) strtol(str, NULL, 10);
        if (errno == 0) {
            m_cfg.dpt_delay = (val < 0) ? 0 : val;
        }
    } else if (strcasecmp(param, "swap_ch12") == 0) {
        int num;
        if (strcasecmp(str, "yes") == 0) num = 1;
        else if (strcasecmp(str, "no") == 0) num = 0;
        else num = (strtol(str, NULL, 10) == 1) ? 1 : 0;
        m_cfg.swap_channels12 = (num == 1);
    }
}

//---------------------------------------------------------
static bool cfg_create_default_work_status_file(const char *fname)
{
    char buf[512] = {0};
    const int fd = open(fname, O_CREAT | O_TRUNC | O_WRONLY, 0640);
    if (fd == -1) {
        return false;
    }

    snprintf(buf, sizeof(buf),
             "dpt_delay=%d\n"
             "swap_ch12=%s\n\n",
             m_cfg.dpt_delay,
             (m_cfg.swap_channels12 ? "yes" : "no"));

    const ssize_t nwrote = write(fd, buf, strlen(buf));
    close(fd);
    return (nwrote > 0);
}

//---------------------------------------------------------
bool cfg_save_work_status(void)
{
    return cfg_create_default_work_status_file(m_cfg.sts_fname);
}

//---------------------------------------------------------
static void cfg_read_work_status(const char *fname)
{
    int fd = open(fname, O_RDONLY, 0640);
    if (fd == -1) {
        if (errno != ENOENT || !cfg_create_default_work_status_file(fname)) {
            return;
        }
        fd = open(fname, O_RDONLY, 0640);
        if (fd == -1) {
            return;
        }
    }
    char text[4 * 1024] = {0};
    const ssize_t nread = read(fd, text, sizeof(text) - 1);
    close(fd);
    if (nread <= 0) {
        return;
    }

    for (char *p = text; *p != '\0'; p++) {
        *p = (*p == '\r') ? '\n' : (char) tolower((unsigned char) *p);
    }
    cfg_parse_params(text, cfg_parse_work_status);
}

//---------------------------------------------------------
static bool cfg_create_default_adc_cfg(const char *fname)
{
    char buf[1024] = {0};
    const int fd = open(fname, O_CREAT | O_TRUNC | O_WRONLY, 0640);
    if (fd == -1) {
        return false;
    }
    snprintf(buf, sizeof(buf),
             "fpgafreq=%u\n"
             "reg_mode0=0x%02X\n"
             "reg_mode1=0x%02X\n"
             "reg_mode3=0x%02X\n"
             "reg_mode4=0x%02X\n"
             "reg_ref=0x%02X\n"
             "scanperiod=%u\n"
             "ref=%.02f\n\n",
             m_cfg.esz7_dev.fpgafreq,
             m_cfg.esz7_dev.reg_mode0,
             m_cfg.esz7_dev.reg_mode1,
             m_cfg.esz7_dev.reg_mode3,
             m_cfg.esz7_dev.reg_mode4,
             m_cfg.esz7_dev.reg_ref,
             m_cfg.esz7_dev.scanperiod,
             m_cfg.esz7_dev.ref);
    const ssize_t nwrote = write(fd, buf, strlen(buf));
    close(fd);
    return (nwrote > 0);
}

//---------------------------------------------------------
static void cfg_parse_params_for_adc(const char *param, const char *str)
{
    if (strcasecmp(param, "fpgafreq") == 0) {
        uint32_t val = (uint32_t) strtoul(str, NULL, 10);
        m_cfg.esz7_dev.fpgafreq = val;
    } else if (strcasecmp(param, "reg_mode0") == 0) {
        m_cfg.esz7_dev.reg_mode0 = (uint8_t) strtoul(str, NULL, 16);
    } else if (strcasecmp(param, "reg_mode1") == 0) {
        m_cfg.esz7_dev.reg_mode1 = (uint8_t) strtoul(str, NULL, 16);
    } else if (strcasecmp(param, "reg_mode3") == 0) {
        m_cfg.esz7_dev.reg_mode3 = (uint8_t) strtoul(str, NULL, 16);
    } else if (strcasecmp(param, "reg_mode4") == 0) {
        m_cfg.esz7_dev.reg_mode4 = (uint8_t) strtoul(str, NULL, 16);
    } else if (strcasecmp(param, "reg_ref") == 0) {
        m_cfg.esz7_dev.reg_ref = (uint8_t) strtoul(str, NULL, 16);
    } else if (strcasecmp(param, "scanperiod") == 0) {
        m_cfg.esz7_dev.scanperiod = (uint32_t) strtoul(str, NULL, 10);
    } else if (strcasecmp(param, "ref") == 0) {
        const float v = strtof(str, NULL);
        m_cfg.esz7_dev.ref = v;
        m_cfg.esz7_dev.scale = v / (float) ((1u << 23u) - 1u);
    } else if (strcasecmp(param, "use_negative") == 0) {
        m_cfg.use_negative = (strtol(str, NULL, 10) == 1);
    }
}

//---------------------------------------------------------
static bool cfg_read_adc_cfg(const char *fname)
{
    int fd = open(fname, O_RDONLY, 0640);
    if (fd == -1) {
        if (errno != ENOENT || !cfg_create_default_adc_cfg(fname)) {
            return false;
        }
        fd = open(fname, O_RDONLY, 0640);
        if (fd == -1) {
            return false;
        }
    }
    char text[4 * 1024] = {0};
    const ssize_t nread = read(fd, text, sizeof(text) - 1);
    close(fd);
    if (nread <= 0) {
        return false;
    }
    cfg_parse_params(text, cfg_parse_params_for_adc);
    return true;
}

//---------------------------------------------------------
static void cfg_parse_main_params(const char *param, const char *str)
{
    if (strcasecmp(param, "lang_cli") == 0) {
        strncpy(m_cfg.lang_cli, str, sizeof(m_cfg.lang_cli) - 1);

    } else if (strcasecmp(param, "lang_srv") == 0) {
        strncpy(m_cfg.lang_srv, str, sizeof(m_cfg.lang_srv) - 1);

    } else if (strcasecmp(param, "cmd_port") == 0) {
        m_cfg.cmd_port = (int) strtol(str, NULL, 10);

    } else if (strcasecmp(param, "telemetrydir") == 0) {
        strncpy(m_cfg.telemetry_dir, str, sizeof(m_cfg.telemetry_dir) - 1);
    }

    const size_t host_name_size = sizeof(m_cfg.atlas_host[0].name) - 1;
    if (strcasecmp(param, "host1") == 0) {
        strncpy(m_cfg.atlas_host[0].name, str, host_name_size);

    } else if (strcasecmp(param, "port11") == 0) {
        m_cfg.atlas_host[0].port1 = (uint16_t) strtol(str, NULL, 10);

    } else if (strcasecmp(param, "port12") == 0) {
        m_cfg.atlas_host[0].port2 = (uint16_t) strtol(str, NULL, 10);

    } else if (strcasecmp(param, "host2") == 0) {
        strncpy(m_cfg.atlas_host[1].name, str, host_name_size);

    } else if (strcasecmp(param, "port21") == 0) {
        m_cfg.atlas_host[1].port1 = (uint16_t) strtol(str, NULL, 10);

    } else if (strcasecmp(param, "port22") == 0) {
        m_cfg.atlas_host[1].port2 = (uint16_t) strtol(str, NULL, 10);

    } else if (strcasecmp(param, "host3") == 0) {
        strncpy(m_cfg.atlas_host[2].name, str, host_name_size);

    } else if (strcasecmp(param, "port31") == 0) {
        m_cfg.atlas_host[2].port1 = (uint16_t) strtol(str, NULL, 10);

    } else if (strcasecmp(param, "port32") == 0) {
        m_cfg.atlas_host[2].port2 = (uint16_t) strtol(str, NULL, 10);

    } else if (strcasecmp(param, "press1_chnum") == 0) {
        const int value = (int) strtol(str, NULL, 10);
        m_cfg.press1_chnum = MIN(value, 4);
        cfg()->total_ps_sensors++;

    } else if (strcasecmp(param, "press2_chnum") == 0) {
        const int value = (int) strtol(str, NULL, 10);
        m_cfg.press2_chnum = MIN(value, 4);
        cfg()->total_ps_sensors++;

    } else if (strcasecmp(param, "hkld_chnum") == 0) {
        const int value = (int) strtol(str, NULL, 10);
        m_cfg.hkld_chnum = MIN(value, 4);
    }
}

//---------------------------------------------------------
static bool cfg_create_default_main_cfg(const char *fname)
{
    const time_t tim = time(NULL);
    const int fd = open(fname, O_CREAT | O_TRUNC | O_WRONLY, 0640);
    if (fd == -1) {
        return false;
    }
    char buf[4 * 1024] = {0};
    snprintf(buf, sizeof(buf),
             "# Created: %s"
             "#\n"
             "host1=\n"
             "port11=%-5d\n"
             "port12=%-5d\n\n"
             "host2=\n"
             "port21=%-5d\n"
             "port22=%-5d\n\n"
             "host3=\n"
             "port31=%-5d\n"
             "port32=%-5d\n\n"
             "proto_ver=0\n"
             "press1_chnum=1        # [1..4]\n"
             "press2_chnum=-1       # [1..4]\n"
             "hkld_chnum=2          # [1..4]\n"
             "\n",
             ctime(&tim),
             DEF_ATLAS_PORT, DEF_ATLAS_PORT + 1,
             DEF_ATLAS_PORT, DEF_ATLAS_PORT + 1,
             DEF_ATLAS_PORT, DEF_ATLAS_PORT + 1);
    const ssize_t nwrote = write(fd, buf, strlen(buf));
    close(fd);
    return (nwrote > 0);
}

//---------------------------------------------------------
static void cfg_read_main_cfg(const char *fname)
{
    int fd = open(fname, O_RDONLY, 0640);
    if (fd == -1) {
        if (errno != ENOENT || !cfg_create_default_main_cfg(fname)) {
            return;
        }
        fd = open(fname, O_RDONLY, 0640);
        if (fd == -1) {
            return;
        }
    }
    char text[4 * 1024] = {0};
    const ssize_t nread = read(fd, text, sizeof(text) - 1);
    close(fd);
    if (nread <= 0) {
        return;
    }
    cfg_parse_params(text, cfg_parse_main_params);
}

//---------------------------------------------------------
bool cfg_read(void)
{
    const char *p = getenv("LANG");
    if (p) {
        strncpy(m_cfg.locale, p, sizeof(m_cfg.locale) - 1);
    }
    static char cfgfilename[1024] = {0};
    snprintf(cfgfilename, sizeof(cfgfilename), "%s/%s.cfg", m_cfg.appdir, "atlas" /*m_cfg.appname*/);
    cfg_read_main_cfg(cfgfilename);

    snprintf(cfgfilename, sizeof(cfgfilename), "%s/adc.cfg", m_cfg.appdir);
    cfg_read_adc_cfg(cfgfilename);

    snprintf(m_cfg.sts_fname, sizeof(m_cfg.sts_fname), "%s/%s.sts", m_cfg.appdir, "atlas" /*m_cfg.appname*/);
    cfg_read_work_status(m_cfg.sts_fname);

    cfg_read_serial_number();
    cfg_check_defaults();
    return true;
}
