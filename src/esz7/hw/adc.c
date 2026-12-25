/**
    \file   adc.c
    \author Aleksey Lekhtin
    \date   Sep 18 2025
    \brief  Working with the ADC installed on the ESZ7 board (with XME0724-20 Soc)
*/

#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <time.h>

#include "adc.h"
#include "crc_ads125h01.h"
#include "dbg.h"
#include "esz7_dev_regs.h"

//---------------------------------------------------------
static volatile DevCmd_t *m_dev_ctrl_adr = NULL;
static volatile DevStat_t *m_dev_stat_adr = NULL;
static volatile uint32_t *m_fpga_ver_reg = NULL;
static volatile uint32_t *m_adc_registr_lo = NULL;
static volatile uint32_t *m_adc_registr_hi = NULL;

static uint8_t m_arbitrary = 0;

//---------------------------------------------------------
volatile DevCmd_t *dev_ctrl_addr(void)
{
    return m_dev_ctrl_adr;
}

//---------------------------------------------------------
volatile DevStat_t *dev_stat_addr(void)
{
    return m_dev_stat_adr;
}

//---------------------------------------------------------
volatile uint32_t *fpga_ver_reg(void)
{
    return m_fpga_ver_reg;
}

//---------------------------------------------------------
static uint8_t new_arbitrary(void)
{
    m_arbitrary++;
    if (m_arbitrary == 0) {
        m_arbitrary = 1;
    }
    return m_arbitrary;
}

//---------------------------------------------------------
static void clear_arbitrary_value(void)
{
    m_arbitrary = 0;
}

//---------------------------------------------------------
static void print_status2(const uint8_t status2, char *msg, int msg_len, const int shortmsg)
{
    *msg = '\0';
    const int num = snprintf(msg, msg_len, "STATUS2:0x%02X", status2);
    msg += num;
    msg_len -= num;
    if (status2 == 0) {
        return;
    }
    if (shortmsg) {
        /* num = */
        snprintf(msg, msg_len, "  CRC2");
        // msg += num;
        // msg_len -= num;
        return;
    }
    if (status2 & 0x10u) {
        /* num = */
        snprintf(msg, msg_len, "  CRC2:CRC error occurred during commands with use of CS2");
        // msg += num;
        // msg_len -= num;
    }
}

//---------------------------------------------------------
static void print_status1(const uint8_t status1, char *msg, int msg_len, const int shortmsg)
{
    *msg = '\0';
    int num = snprintf(msg, msg_len, "STATUS1:0x%02X", status1);
    msg += num;
    msg_len -= num;
    if (status1 == 0) {
        return;
    }
    if (status1 & 0x80u) {
        if (shortmsg) {
            num = snprintf(msg, msg_len, " PGA_ONL");
        } else {
            num = snprintf(msg, msg_len, "  PGA_ONL: (PGA Output Negative Low Alarm)");
        }
        msg += num;
        msg_len -= num;
    }
    if (status1 & 0x40u) {
        if (shortmsg) {
            num = snprintf(msg, msg_len, " PGA_ONH");
        } else {
            num = snprintf(msg, msg_len, "  PGA_ONH: (PGA Output Negative High Alarm)");
        }
        msg += num;
        msg_len -= num;
    }
    if (status1 & 0x20u) {
        if (shortmsg) {
            num = snprintf(msg, msg_len, "  PGA_OPL");
        } else {
            num = snprintf(msg, msg_len, "  PGA_OPL: (PGA Output Positive Low Alarm)");
        }
        msg += num;
        msg_len -= num;
    }
    if (status1 & 0x10u) {
        if (shortmsg) {
            num = snprintf(msg, msg_len, "  PGA_OPH");
        } else {
            num = snprintf(msg, msg_len, "  PGA_OPH: (PGA Output Positive High Alarm)");
        }
        msg += num;
        msg_len -= num;
    }
    if (status1 & 0x08u) {
        if (shortmsg) {
            num = snprintf(msg, msg_len, "  PGA_INL");
        } else {
            num = snprintf(msg, msg_len, "  PGA_INL: (PGA Input Negative Low Alarm)");
        }
        msg += num;
        msg_len -= num;
    }
    if (status1 & 0x04u) {
        if (shortmsg) {
            num = snprintf(msg, msg_len, "  PGA_INH");
        } else {
            num = snprintf(msg, msg_len, "  PGA_INH: (PGA Input Negative High Alarm)");
        }
        msg += num;
        msg_len -= num;
    }
    if (status1 & 0x02u) {
        if (shortmsg) {
            num = snprintf(msg, msg_len, "  PGA_IPL");
        } else {
            num = snprintf(msg, msg_len, "  PGA_IPL: (PGA Input Positive Low Alarm)");
        }
        msg += num;
        msg_len -= num;
    }
    if (status1 & 0x01u) {
        if (shortmsg) {
            /* num = */
            snprintf(msg, msg_len, "  PGA_IPH");
        } else {
            /* num = */
            snprintf(msg, msg_len, "  PGA_IPH: (PGA Input Positive High Alarm)");
        }
        // msg += num;
        // msg_len -= num;
    }
}

//---------------------------------------------------------
static void print_status0(const uint8_t status0, char *msg, int msg_len, const int shortmsg)
{
    int num;
    *msg = '\0';
    if (shortmsg) {
        num = snprintf(msg, msg_len, "STATUS0:0x%02X", status0);
        msg += num;
        msg_len -= num;
        if (status0 & 0x40u) {
            num = snprintf(msg, msg_len, " CRC1");
            msg += num;
            msg_len -= num;
        }
        if (status0 & 0x10u) {
            num = snprintf(msg, msg_len, " STAT12");
            msg += num;
            msg_len -= num;
        }
        if (status0 & 0x08u) {
            num = snprintf(msg, msg_len, " REFALM");
            msg += num;
            msg_len -= num;
        }
        if (status0 & 0x04u) {
            num = snprintf(msg, msg_len, " DRDY");
            msg += num;
            msg_len -= num;
        }
        if (status0 & 0x02u) {
            num = snprintf(msg, msg_len, " CLOCK");
            msg += num;
            msg_len -= num;
        }
        if (status0 & 0x01u) {
            /* num = */
            snprintf(msg, msg_len, " RESET");
            // msg += num;
            // msg_len -= num;
        }
        return;
    }

    num = snprintf(msg, msg_len, "STATUS0: 0x%02X -", status0);
    msg += num;
    msg_len -= num;

    if (status0 & 0x40u) {
        num = snprintf(msg, msg_len, " CRC1:CRC error occurred during commands using CS1, ");
        msg += num;
        msg_len -= num;
    }
    if (status0 & 0x10u) {
        num = snprintf(msg, msg_len, " STAT12:Error logged in the STATUS1 or STATUS2 registers, ");
        msg += num;
        msg_len -= num;
    }
    if (status0 & 0x08u) {
        num = snprintf(msg, msg_len, " REFALM:Reference low alarm, ");
        msg += num;
        msg_len -= num;
    }
    if (status0 & 0x04u) {
        num = snprintf(msg, msg_len, " DRDY:Conversion obj are new from the last obj read, ");
        msg += num;
        msg_len -= num;
    }
    if (status0 & 0x02u) {
        num = snprintf(msg, msg_len, " CLOCK:ADC clock is external, ");
        msg += num;
        msg_len -= num;
    }
    if (status0 & 0x01u) {
        snprintf(msg, msg_len, " RESET:Indicates an ADC reset has occurred");
    }
}

//---------------------------------------------------------
static const char *CmdOpCodeName(const cmd_op_t cmdcode)
{
    if (cmdcode == CmdReadDevStat) {
        return "CmdReadDevStat";
    }
    if (cmdcode == CmdSetAdcWorkMode) {
        return "CmdSetAdcWorkMode";
    }
    if (cmdcode == CmdSetAdcTmr) {
        return "CmdSetAdcTmr";
    }
    if (cmdcode == CmdSetDirectCommand) {
        return "CmdSetDirectCommand";
    }
    return "UNKN";
}

//---------------------------------------------------------
static bool CmdDirectCommand(AdcRequset_t *req)
{
    req->resp = (AdcResp_t){0};
    DBG_VERBOSE("-- ADC-%u %s(%u), obj: 0x%02X\n",
                  req->channel, name_adc_cmd(req->cmdop), req->cmdop, req->data);

    // channel: 1..4
    if (req->channel > 4) {
        strncpy(req->errors, "invalid ADC number", sizeof(req->errors) - 1);
        return false;
    }

    if (req->cmdop == CMDOP_RESET) {
        const uint32_t value = *m_adc_registr_hi; // to reset FPGA State Machine.
        DBG_VERBOSE("fpga state reset - adc_reg_hi: 0x%02X\n", value);
    }

    if (req->cmdop & CMDOP_RREG || req->cmdop & CMDOP_WREG) {
        uint8_t reg_num = 0x7F; // let it be wrong number
        if (req->cmdop & CMDOP_RREG) {
            reg_num = req->cmdop & (~CMDOP_RREG);
        } else if (req->cmdop & CMDOP_WREG) {
            reg_num = req->cmdop & (~CMDOP_WREG);
        }
        if (reg_num > 0x12) {
            strncpy(req->errors, "Invalid command - allowed numbers is 0..12h", sizeof(req->errors) - 1);
            return false;
        }
    }

    if (!(req->cmdop & CMDOP_WREG)) {
        req->data = new_arbitrary();
    }

    // 1. send command
    CmdParam_t cmd_param;
    cmd_param.bits.AdcCommand = req->cmdop;
    cmd_param.bits.AdcCmdData = req->data;
    cmd_param.bits.AdcCmdCrc = calculateCRC((uint8_t *)&cmd_param.value, 2);
    req->crc = cmd_param.bits.AdcCmdCrc;

    req->cmd.bits.CmdOpCode = CmdSetDirectCommand;
    //req->cmd.bits.CmdParam = param[0] | (param[1] << 8) | (param[2] << 16);
    req->cmd.bits.CmdParam = cmd_param.value;
    req->cmd.bits.AdcChannels = channel_to_onehot(req->channel);

    DBG_VERBOSE("DevCmd: 0x%08X (%s:%u, ch:%u, cmdop: 0x%02X (%s), obj: 0x%02X, crc: 0x%02X)\n",
                  req->cmd.value, CmdOpCodeName(req->cmd.bits.CmdOpCode), req->cmd.bits.CmdOpCode,
                  req->cmd.bits.AdcChannels, (req->cmd.bits.CmdParam >> 0u) & 0x00FFu,
                  name_adc_cmd(req->cmdop), (req->cmd.bits.CmdParam >> 8u) & 0x00FFu,
                  (req->cmd.bits.CmdParam >> 16u) & 0x00FFu);

    adc__write_dev_ctrl(req->cmd.value);

    // 2.
    DBG_VERBOSE("wait_adc_ready( ADC-%d )\n", req->channel);
    if (!adc__wait_ready(req->channel)) {
        snprintf(req->errors, sizeof(req->errors), "ADC-%d not ready", req->channel);
        return false;
    }

    // 3. set response
    const uint32_t valueLo = *m_adc_registr_lo;
    const uint32_t valueHi = *m_adc_registr_hi;
    DBG_VERBOSE("AdcRegLo::%p => 0x%08X\n", (void *)m_adc_registr_lo, valueLo);
    DBG_VERBOSE("AdcRegHi::%p => 0x%08X\n", (void *)m_adc_registr_hi, valueHi);
    req->resp.value = ((uint64_t)valueHi << 32) | valueLo;
    return true; // no errors
}

//---------------------------------------------------------
static void print_status(const int channel, const uint8_t status0, const int shortmsg)
{
    // channel:  1..4
    // shortmsg: print less of noise
    char msg0[1024];
    print_status0(status0, msg0, sizeof(msg0), shortmsg);
    printf("%s", msg0);

    // CRC1 STAT12
    AdcRequset_t req = {0};
    req.channel = channel;
    req.cmdop = CMDOP_RREG + RegStatus1;
    if (CmdDirectCommand(&req)) {
        const uint8_t status1 = req.resp.bits.AdcLsbData;
        char msg1[1024];
        print_status1(status1, msg1, sizeof(msg1), shortmsg);
        printf("  %s", msg1);
    }

    req.cmdop = CMDOP_RREG + RegStatus2;
    if (CmdDirectCommand(&req)) {
        const uint8_t status2 = req.resp.bits.AdcLsbData;
        char msg2[1024];
        print_status2(status2, msg2, sizeof(msg2), shortmsg);
        printf("  %s", msg2);
    }
    putchar('\n');
}

//---------------------------------------------------------
static void print_adc_resp(const AdcResp_t *resp)
{
    DBG_ERROR("AdcResp: Echo cmdop: 0x%02X, obj: 0x%02X CRC: 0x%02X\n",
           resp->bits.EchoCmd, resp->bits.EchoData, resp->bits.EchoCrc);
    DBG_ERROR("         Status: 0x%02X, "
           "Msb: 0x%02X, Mid: 0x%02X, Lsb: 0x%02X, Out CRC: 0x%02X\n",
           resp->bits.AdcStatus, resp->bits.AdcMsbData, resp->bits.AdcMidData,
           resp->bits.AdcLsbData, resp->bits.AdcCrcResp);
}

//---------------------------------------------------------
static bool adc_check_response(AdcRequset_t *req)
{
    const AdcResp_t *resp = &req->resp;

    // 1. check for errors
    bool err = false;
    if (resp->bits.EchoCmd != req->cmdop) {
        err = true;
    }
    if (resp->bits.EchoData != req->data) {
        err = true;
    }
    if (resp->bits.EchoCrc != req->crc) {
        err = true;
    }
    if (resp->bits.AdcStatus & 0x40) {
        err = true; // CRC1 Error
    }
    if (resp->bits.AdcStatus & 0x10) {
        err = true; // STAT12 Error Flag
    }

    if (err) {
        DBG_ERROR("ERROR: DevCmd:0x%08X (%s:%u, ch:%u, cmdop: 0x%02X (%s), obj: 0x%02X, crc: 0x%02X)\n",
                    req->cmd.value,
                    CmdOpCodeName(req->cmd.bits.CmdOpCode),
                    req->cmd.bits.CmdOpCode,
                    req->cmd.bits.AdcChannels,
                    (req->cmd.bits.CmdParam >> 0) & 0x00FF,
                    name_adc_cmd(req->cmdop),
                    (req->cmd.bits.CmdParam >> 8) & 0x00FF,
                    (req->cmd.bits.CmdParam >> 16) & 0x00FF);
        if (debug_level >= TRACE_LEVEL_TRACE) {
            print_adc_resp(&req->resp);
        }
    }

    // 2. check echo error
    if (err) {
        bool echo_error = false;
        if (resp->bits.EchoCmd != req->cmdop) {
            echo_error = true;
            snprintf(req->errors, sizeof(req->errors),
                     "Echo CMD  mismatch (0x%02X != 0x%02X)",
                     resp->bits.EchoCmd, req->cmdop);
        } else if (resp->bits.EchoData != req->data) {
            echo_error = true;
            snprintf(req->errors, sizeof(req->errors),
                     "Echo DATA mismatch (0x%02X != 0x%02X)",
                     resp->bits.EchoData, req->data);
        } else if (resp->bits.EchoCrc != req->crc) {
            echo_error = true;
            if (resp->bits.EchoCrc == (uint8_t)~req->crc) {
                uint8_t param[3];
                param[0] = req->cmdop;
                param[1] = req->data;
                const uint8_t crc = calculateCRC(param, 2);
                snprintf(req->errors, sizeof(req->errors),
                         "Echo CRC  mismatch (0x%02X != 0x%02X)\n"
                         "error in request CRC (0x%02X, expected 0x%02X)",
                         resp->bits.EchoCrc, req->crc,
                         resp->bits.EchoCrc, crc);
            } else {
                snprintf(req->errors, sizeof(req->errors),
                         "Echo CRC  mismatch (0x%02X != 0x%02X)",
                         resp->bits.EchoCrc, req->crc);
            }
        }

        if (!echo_error) {
            if (debug_level >= TRACE_LEVEL_VERBOSE) {
                // channel: 1..4
                print_status(req->channel, resp->bits.AdcStatus, 0);
            }
        }

        return false;
    }

    // 6. check response obj CRC and update errors description
    uint8_t res[4] = {0};
    uint8_t crc;

    if (req->cmdop == CMDOP_RDATA) {
        res[0] = resp->bits.AdcStatus;
        res[1] = resp->bits.AdcMsbData;
        res[2] = resp->bits.AdcMidData;
        res[3] = resp->bits.AdcLsbData;
        crc = calculateCRC(res, 4);
        if (crc != resp->bits.AdcCrcResp) {
            err = true;
            if (debug_level >= TRACE_LEVEL_VERBOSE) {
                print_adc_resp(resp);
            }
            snprintf(req->errors, sizeof(req->errors),
                     "CRC mismatch (0x%02X != 0x%02X)\n"
                     "Verification CRC for '%02X %02X %02X %02X' => 0x%02X",
                     crc, resp->bits.AdcCrcResp, res[0], res[1], res[2], res[3], crc);
        }
    } else if (req->cmdop & CMDOP_RREG) {
        res[0] = resp->bits.AdcLsbData;
        crc = calculateCRC(res, 1);
        if (crc != resp->bits.AdcCrcResp) {
            err = true;
            if (debug_level >= TRACE_LEVEL_VERBOSE) {
                print_adc_resp(resp);
            }
            snprintf(req->errors, sizeof(req->errors),
                     "Verification CRC for 'Lsb: %02X' => 0x%02X\n"
                     "CRC mismatch (0x%02X != Out CRC:0x%02X)",
                     res[0], crc, crc, resp->bits.AdcCrcResp);
        }
    } else if (req->cmdop & CMDOP_WREG) {
        if (resp->bits.EchoCrc != req->crc) {
            err = true;
            if (debug_level >= TRACE_LEVEL_VERBOSE) {
                print_adc_resp(resp);
            }
            snprintf(req->errors, sizeof(req->errors),
                     "CRC mismatch (0x%02X != 0x%02X)",
                     resp->bits.EchoCrc, req->crc);
        }
    } else {
        if (debug_level >= TRACE_LEVEL_VERBOSE) {
            print_adc_resp(resp);
        }
    }

    //
    if (err) {
        return false;
    }
    return true;
}

//---------------------------------------------------------
static bool make_direct_command(AdcRequset_t *req)
{
    if (!CmdDirectCommand(req)) {
        return false;
    }

    if (!adc_check_response(req)) {
        return false;
    }
    return true;
}

//---------------------------------------------------------
uint8_t channel_to_onehot(uint8_t channel)
{
    // Converts channel number to hex-representation for device
    if (channel < 1 || channel > 4) {
        channel = 1;
    }
    return (1 << (channel - 1));
}

//---------------------------------------------------------
const char *name_adc_reg(const uint8_t reg_num)
{
    if (reg_num == 0x00)
        return "ID";
    if (reg_num == 0x01)
        return "STATUS0";
    if (reg_num == 0x02)
        return "MODE0";
    if (reg_num == 0x03)
        return "MODE1";
    if (reg_num == 0x04)
        return "RESRVD";
    if (reg_num == 0x05)
        return "MODE3";
    if (reg_num == 0x06)
        return "REF";
    if (reg_num == 0x07)
        return "OFCAL0";
    if (reg_num == 0x08)
        return "OFCAL1";
    if (reg_num == 0x09)
        return "OFCAL2";
    if (reg_num == 0x0a)
        return "FSCAL0";
    if (reg_num == 0x0b)
        return "FSCAL1";
    if (reg_num == 0x0c)
        return "FSCAL2";
    if (reg_num == 0x0d)
        return "RESRVD";
    if (reg_num == 0x0e)
        return "RESRVD";
    if (reg_num == 0x0f)
        return "RESRVD";
    if (reg_num == 0x10)
        return "MODE4";
    if (reg_num == 0x11)
        return "STATUS1";
    if (reg_num == 0x12)
        return "STATUS2";
    return "UNKN";
}

//---------------------------------------------------------
const char *name_adc_cmd(const uint8_t cmdcode)
{
    static char buf[32];
    if (cmdcode == 0)
        return "NOP";
    if (cmdcode == 0x06)
        return "RESET";
    if (cmdcode == 0x08)
        return "START";
    if (cmdcode == 0x0A)
        return "STOP";
    if (cmdcode == 0x12)
        return "RDATA";
    if (cmdcode == 0x16)
        return "OFSCAL";
    if (cmdcode == 0x17)
        return "GANCAL";

    if (cmdcode >= 0x20 && cmdcode <= 0x20 + 0x12) {
        snprintf(buf, sizeof(buf), "Read  %s", name_adc_reg(cmdcode - 0x20));
        return buf;
    }

    if (cmdcode >= 0x40 && cmdcode <= 0x40 + 0x12) {
        snprintf(buf, sizeof(buf), "Write %s", name_adc_reg(cmdcode - 0x40));
        return buf;
    }

    return "UNKN";
}

//---------------------------------------------------------
void adc__write_dev_ctrl(const uint32_t raw_cmd)
{
    __sync_synchronize(); // ARM DMB: завершаем все предыдущие операции с памятью
    *(volatile uint32_t *)m_dev_ctrl_adr = raw_cmd; // Строго одна 32-битная инструкция STR
    __sync_synchronize(); // ARM DMB: выталкиваем транзакцию в шину AXI немедленно
}

//---------------------------------------------------------
static uint32_t read_dev_stat(void)
{
    __sync_synchronize();
    return *(const volatile uint32_t *)m_dev_stat_adr; // Строго одно 32-битное чтение LDR
}

//---------------------------------------------------------
bool adc__wait_ready(const int channel)
{
    // Даём FSM ПЛИС 2 мкс на старт SPI-транзакции и установку флага AdcBusy,
    // чтобы не проскочить проверку на 0-й итерации в Release (-O2)
    nanosleep(&(struct timespec){.tv_sec = 0, .tv_nsec = 2000}, NULL);

    const uint32_t mask = (1u << (channel - 1u));
    DevStat_t stat = {0};

    for (int counter = 0; counter < 200; counter++) {
        adc__read_dev_status(&stat);

        if (stat.bits.DevErr & mask) {
            DBG_FATAL("ERROR: ExtDev-%d has an error\n", channel);
            return false;
        }
        if (!(stat.bits.AdcBusy & mask)) {
            return true;
        }
        nanosleep(&(struct timespec){.tv_sec = 0, .tv_nsec = 100 * 1000}, NULL);
    }

    DBG_FATAL("ERROR: ADC-%d not ready\n", channel);
    return false;
}

//---------------------------------------------------------
const char *adc__print_dev_status(const DevStat_t *status)
{
    static char buf[256] = {0};
    snprintf(buf, sizeof(buf) - 1, "AdcMode: 0x%X (%u %u %u %u), AdcBusy: %u %u %u %u, AdcErr:0x%X, DevErr:0x%X",
             status->bits.AdcMode,
             (status->bits.AdcMode >> 3) & 0x01,
             (status->bits.AdcMode >> 2) & 0x01,
             (status->bits.AdcMode >> 1) & 0x01,
             (status->bits.AdcMode >> 0) & 0x01,
             (status->bits.AdcBusy >> 3) & 0x01,
             (status->bits.AdcBusy >> 2) & 0x01,
             (status->bits.AdcBusy >> 1) & 0x01,
             (status->bits.AdcBusy >> 0) & 0x01,
             status->bits.AdcErr,
             status->bits.DevErr);
    return buf;
}

//---------------------------------------------------------
const char *adc__print_response_details(const uint8_t reg_num, const uint8_t value)
{
    static char buf[128];
    buf[0] = '\0';

    if (reg_num == RegID) {
        snprintf(buf, sizeof(buf), "%-7s", name_adc_reg(reg_num));
        return buf;
    }

    if (reg_num == RegStatus0) {
        const uint8_t CRC1 = (value & 0x40u) >> 6u;
        const uint8_t STAT12 = (value & 0x10u) >> 4u;
        const uint8_t REFALM = (value & 0x08u) >> 3u;
        const uint8_t DRDY = (value & 0x04u) >> 2u;
        const uint8_t CLOCK = (value & 0x02u) >> 1u;
        const uint8_t RESET = (value & 0x01u);
        snprintf(buf, sizeof(buf), "%-7s - CRC1:%u, STAT12:%u, REFALM:%u, DRDY:%u, CLOCK:%u, RESET:%u",
                 name_adc_reg(reg_num), CRC1, STAT12, REFALM, DRDY, CLOCK, RESET);
        return buf;
    }
    if (reg_num == RegStatus1) {
        snprintf(buf, sizeof(buf), "%-7s", name_adc_reg(reg_num));
        return buf;
    }
    if (reg_num == RegStatus2) {
        const uint8_t CRC2 = (value & 0x10u) >> 4u;
        const uint8_t ID2 = value & 0x0Fu;
        snprintf(buf, sizeof(buf), "%-7s - CRC2:%u, REV_ID2:%Xh", name_adc_reg(reg_num), CRC2, ID2);
        return buf;
    }
    if (reg_num == RegMode0) {
        const uint8_t DRT = (value >> 3u) & 0x1Fu;
        const uint8_t FLT = value & 0x07u;
        snprintf(buf, sizeof(buf), "%-7s - Data Rate: 0x%02X, Filter: 0x%02X", name_adc_reg(reg_num), DRT, FLT);
        return buf;
    }
    if (reg_num == RegMode1) {
        const uint8_t CNV = (value >> 4u) & 0x01u;
        const uint8_t DLY = (value & 0x0Fu);
        snprintf(buf, sizeof(buf), "%-7s - Conversion Mode:%u (%s), Delay: 0x%02X",
                 name_adc_reg(reg_num), CNV, (CNV == 1 ? "Pulse" : "Conts"), DLY);
        return buf;
    }
    if (reg_num == RegMode3) {
        const uint8_t STATENB = (value >> 6u) & 0x01u;
        snprintf(buf, sizeof(buf), "%-7s - STATENB:%u", name_adc_reg(reg_num), STATENB);
        return buf;
    }
    if (reg_num == RegMode4) {
        const uint8_t MUX = (value >> 4u) & 0x07u;
        const uint8_t GAIN = (value & 0x0Fu);
        snprintf(buf, sizeof(buf), "%-7s - MUX: 0x%02X (Input %s%s), Gain: 0x%02X",
                 name_adc_reg(reg_num),
                 MUX, (MUX == 0x00 ? "External" : ""),
                 (MUX == 0x05 ? "Internal" : ""), GAIN);
        return buf;
    }
    if (reg_num == RegRef) {
        const uint8_t RMUX = (value & 0x0Fu);
        snprintf(buf, sizeof(buf), "%-7s - RMUX: 0x%02X (Reference %s%s)",
                 name_adc_reg(reg_num),
                 RMUX, (RMUX == 0x05 ? "AVDD" : ""), (RMUX == 0x0A ? "External" : ""));
        return buf;
    }
    if (reg_num == RegOFCAL0) {
        snprintf(buf, sizeof(buf), "%-7s", name_adc_reg(reg_num));
        return buf;
    }
    if (reg_num == RegOFCAL1) {
        snprintf(buf, sizeof(buf), "%-7s", name_adc_reg(reg_num));
        return buf;
    }
    if (reg_num == RegOFCAL2) {
        snprintf(buf, sizeof(buf), "%-7s", name_adc_reg(reg_num));
        return buf;
    }
    if (reg_num == RegFSCAL0) {
        snprintf(buf, sizeof(buf), "%-7s", name_adc_reg(reg_num));
        return buf;
    }
    if (reg_num == RegFSCAL1) {
        snprintf(buf, sizeof(buf), "%-7s", name_adc_reg(reg_num));
        return buf;
    }
    if (reg_num == RegFSCAL2) {
        snprintf(buf, sizeof(buf), "%-7s", name_adc_reg(reg_num));
        return buf;
    }
    snprintf(buf, sizeof(buf), "%-7s", "RESRVD");
    return buf;
}

//---------------------------------------------------------
bool adc__reset(const int channel)
{
    // channel: 1..4
    AdcRequset_t req = {0};
    req.channel = channel;
    req.cmdop = CMDOP_RESET;

    if (!make_direct_command(&req)) {
        clear_arbitrary_value();
        return false;
    }
    clear_arbitrary_value();
    return true;
}

//---------------------------------------------------------
bool adc__read_id(const int channel, uint8_t *id)
{
    // channel: 1..4
    if (id) {
        *id = 0;
    }
    AdcRequset_t req = {0};
    req.channel = channel;
    req.cmdop = CMDOP_RREG + RegID;
    if (!make_direct_command(&req)) {
        DBG_TRACE("FAIL\n");
        return false;
    }
    if (id) {
        *id = req.resp.bits.AdcLsbData;
    }
    DBG_TRACE("id: 0x%02X\n", *id);
    return true;
}

//---------------------------------------------------------
void adc__read_dev_status(DevStat_t *status)
{
    if (!m_dev_ctrl_adr || !m_dev_stat_adr) {
        status->value = 0;
        return;
    }

    DevCmd_t cmd = {0};
    cmd.bits.CmdOpCode = CmdReadDevStat;
    cmd.bits.CmdParam = 0;

    adc__write_dev_ctrl(cmd.value);

    // Небольшая пауза на обновление регистра статуса в ПЛИС (несколько тактов 100 МГц)
    for (volatile int d = 0; d < 50; d++) {
        __asm__ volatile("nop");
    }

    status->value = read_dev_stat();
}

//---------------------------------------------------------
bool adc__read_register(const int channel, const reg_map_t reg_num, uint8_t *value)
{
    // channel: 1..4
    AdcRequset_t req = {0};
    req.channel = channel;
    req.cmdop = CMDOP_RREG + reg_num;

    if (!make_direct_command(&req)) {
        DBG_FATAL("[%s] %s\n", name_adc_reg(reg_num), req.errors);
        DBG_FATAL("ch:%02X cmdop:%02X data:%02X status: %02X\n",
                    req.channel, req.cmdop, req.data, req.resp.bits.AdcStatus);
        return false;
    }
    if (value) {
        *value = req.resp.bits.AdcLsbData;
    }
    return true;
}

//---------------------------------------------------------
bool adc__write_register(const int channel, const reg_map_t reg_num, const uint8_t value)
{
    // channel: 1..4
    AdcRequset_t req = {0};
    req.channel = channel;
    req.cmdop = CMDOP_WREG + reg_num;
    req.data = value;

    if (!make_direct_command(&req)) {
        DBG_ERROR("FAILED - %s\n", req.errors);
        return false;
    }

    // check re-read
    req.cmdop = CMDOP_RREG + reg_num;
    if (!make_direct_command(&req)) {
        DBG_FATAL("\nFAILED - %s\n\n", req.errors);
        return false;
    }
    if (req.resp.bits.AdcLsbData != value) {
        DBG_FATAL("\nwriting 0x%02X to register %Xh FAILED - re-reading returns 0x%02X\n\n", value, reg_num,
                    req.resp.bits.AdcLsbData);
        return false;
    }
    return true;
}

//---------------------------------------------------------
void adc__clear_regs_addr(void)
{
    m_fpga_ver_reg = NULL;
    m_dev_ctrl_adr = NULL;
    m_dev_stat_adr = NULL;
    m_adc_registr_lo = NULL;
    m_adc_registr_hi = NULL;
}

//---------------------------------------------------------
void adc__setup_regs_addr(void *reg_mem_map)
{
    m_fpga_ver_reg = (volatile uint32_t *)((char *)reg_mem_map + FMWREG_ADDR);
    m_dev_ctrl_adr = (volatile DevCmd_t *)((char *)reg_mem_map + DEVCTRL_ADDR);
    m_dev_stat_adr = (volatile DevStat_t *)((char *)reg_mem_map + DEVSTAT_ADDR);
    m_adc_registr_lo = (volatile uint32_t *)((char *)reg_mem_map + ADCREGL_ADDR);
    m_adc_registr_hi = (volatile uint32_t *)((char *)reg_mem_map + ADCREGH_ADDR);
    DBG_TRACE("Firmware Vers:     %p (0x%02x)\n", (void *)m_fpga_ver_reg, FMWREG_ADDR);
    DBG_TRACE("Device status:     %p (0x%02x)\n", (void *)m_dev_stat_adr, DEVSTAT_ADDR);
    DBG_TRACE("Device control:    %p (0x%02x)\n", (void *)m_dev_ctrl_adr, DEVCTRL_ADDR);
    DBG_TRACE("ADC register LO:   %p (0x%02x)\n", (void *)m_adc_registr_lo, ADCREGL_ADDR);
    DBG_TRACE("ADC register Hi:   %p (0x%02x)\n", (void *)m_adc_registr_hi, ADCREGH_ADDR);
}
