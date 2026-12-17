/**
  \file   packet.c
  \author Aleksey Lekhtin
  \date   April 1, 2024
  \brief  The packet content
  */

#include <assert.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>

#ifdef __linux__

#include <ctype.h>
#include <netinet/in.h>

#endif

#ifdef _WIN32
#include <winsock.h>
#endif

#include "dbg.h"
#include "cmd_pkt.h"
#include "log.h"

//---------------------------------------------------------
/**
 * @brief Create copy of packet
 * @param packet - incoming packet
 * @return created copy of packet
 */
cmd_pkt_t *cmd_pkt_clone(const cmd_pkt_t *packet)
{
    uint32_t packetsize = packet->header.pckt_size;
    cmd_pkt_t *pkt = (cmd_pkt_t *) malloc(packetsize);
    assert(pkt != NULL);
    memcpy(pkt, packet, packetsize);
    return pkt;
}

//---------------------------------------------------------
void cmd_pkt_ntoh(cmd_pkt_t *packet)
{
    if (!packet) {
        return;
    }
    packet->header.hdr_size = ntohl(packet->header.hdr_size);
    packet->header.pckt_size = ntohl(packet->header.pckt_size);
    packet->header.data_len = ntohl(packet->header.data_len);
    packet->value = be64toh(packet->value);
}

//---------------------------------------------------------
void cmd_pkt_hton(cmd_pkt_t *packet)
{
    if (!packet) {
        return;
    }
    packet->header.hdr_size = htonl(packet->header.hdr_size);
    packet->header.pckt_size = htonl(packet->header.pckt_size);
    packet->header.data_len = htonl(packet->header.data_len);
    packet->value = htobe64(packet->value);
}

//---------------------------------------------------------
cmd_pkt_t *cmd_pkt_create(const pckt_cmd_t cmd, const char *data, size_t datalen)
{
    bool ok = true;
    if (datalen > MAX_PCKT_SIZE) {
        printf("data is too huge (%d > %d) will be сuted", datalen, MAX_PCKT_SIZE);
        datalen = MAX_PCKT_SIZE;
        ok = false;
    }

    size_t packetsize = sizeof(cmd_pkt_t) + datalen;
    cmd_pkt_t *pckt = (cmd_pkt_t *) calloc(1, packetsize);
    pckt->cmd = cmd;
    pckt->header = (cmd_pkt_hdr_t){
            .ver = PKT_VER,
            .hdr_size = sizeof(cmd_pkt_hdr_t),
            .data_len = datalen,
            .pckt_size = packetsize,
            .errcode = (ok ? PKT_OK : PKT_WRONG),
            .mark = '@',
            .zero = 0,
    };
    memcpy(&pckt->header.sign, PKT_SIGN, sizeof(PKT_SIGN));

    for (int i = 0; i < (int) sizeof(pckt->header.reserv); i++) {
        pckt->header.reserv[i] = (i % 2 ? 0x77 : 0x55);
    }
    pckt->header.reserv[0] = 0xAA;

    if (datalen > 0) {
        char *data_ptr = (char *) pckt + sizeof(cmd_pkt_t);
        memcpy(data_ptr, data, datalen);
    }

    DBG_TRACE("hdr_t: %d, stuff: %d, data: %d - total size of packet: %d (%d)\n",
              (int) sizeof(cmd_pkt_hdr_t),
              (int) (sizeof(cmd_pkt_t) - sizeof(cmd_pkt_hdr_t)),
              pckt->header.data_len,
              (int) (sizeof(cmd_pkt_t) + pckt->header.data_len),
              pckt->header.pckt_size);
    return pckt;
}

//---------------------------------------------------------
cmd_pkt_t *cmd_pkt_make_cmd(const pckt_cmd_t cmd, const char *data, size_t datalen)
{
    DBG_VERBOSE("+\n");
    cmd_pkt_t *packet = cmd_pkt_create(cmd, data, datalen);
    DBG_TRACE("cmd: %u (%s)\n", packet->cmd, cmd_pkt_cmd_string(packet->cmd));
    return packet;
}

//---------------------------------------------------------
const char *cmd_pkt_data(const cmd_pkt_t *packet, uint32_t *datalen)
{
    assert(packet != NULL);
    uint32_t len = packet->header.data_len;
    if (datalen) {
        *datalen = len;
    }
    if (len == 0) {
        return NULL;
    }
    char *ptr = (char *) packet + sizeof(cmd_pkt_t);
    return ptr;
}

//---------------------------------------------------------
bool cmd_pkt_check(const char *bytes, size_t byteslen, char *errormsg, size_t errmsgsize)
{
    char buf[256] = {0};
    if (byteslen < (int) sizeof(cmd_pkt_hdr_t)) {
        snprintf(buf, sizeof(buf),
                 "BAD DATA - a less than the required header (size:%d < header:%d)",
                 byteslen, (int) sizeof(cmd_pkt_hdr_t));
        if (errormsg && errmsgsize > 0) {
            strncpy(errormsg, buf, errmsgsize - 1);
        }
        LOG(ERROR, "%s\n", buf);
        DBG_ERROR("%s\n", buf);
        return false;
    }

    cmd_pkt_t *packet = (cmd_pkt_t *) bytes;

    size_t hdr_size = packet->header.hdr_size;
    if (hdr_size != (int) sizeof(cmd_pkt_hdr_t)) {
        data_hexdump(bytes, byteslen);
        snprintf(buf, sizeof(buf),
                 "BAD PACKET - unexpected header size (got size:%d != header_t:%d)",
                 hdr_size, (int) sizeof(cmd_pkt_hdr_t));
        if (errormsg && errmsgsize > 0) {
            strncpy(errormsg, buf, errmsgsize - 1);
        }
        LOG(ERROR, "%s\n", buf);
        DBG_ERROR("%s\n", buf);
        return false;
    }

    size_t pkt_size = packet->header.pckt_size;
    if (pkt_size > byteslen) {
        data_hexdump(bytes, byteslen);
        snprintf(buf, sizeof(buf),
                 "BAD PACKET - size in header is greater than number of bytes (size:%d > bytes:%d)",
                 pkt_size, byteslen);
        if (errormsg && errmsgsize > 0) {
            strncpy(errormsg, buf, errmsgsize - 1);
        }
        LOG(ERROR, "%s\n", buf);
        DBG_ERROR("%s\n", buf);
        return false;
    }

    if (pkt_size < (int) sizeof(cmd_pkt_hdr_t)) {
        data_hexdump(bytes, byteslen);
        snprintf(buf, sizeof(buf),
                 "BAD PACKET - size in header a less than require (size:%d < header:%d)",
                 pkt_size, (int) sizeof(cmd_pkt_hdr_t));
        if (errormsg && errmsgsize > 0) {
            strncpy(errormsg, buf, errmsgsize - 1);
        }
        LOG(ERROR, "%s\n", buf);
        DBG_ERROR("%s\n", buf);
        return false;
    }

    size_t datalen;
    const char *data = cmd_pkt_data(packet, &datalen);

    if (((int) sizeof(cmd_pkt_t) + datalen) != byteslen) {
        data_hexdump(bytes, byteslen);
        snprintf(buf, sizeof(buf), "BAD PACKET (fix packet part:%d + data bytes:%d != packet size:%d)",
                 sizeof(cmd_pkt_t), datalen, byteslen);
        if (errormsg && errmsgsize > 0) {
            strncpy(errormsg, buf, errmsgsize - 1);
        }
        LOG(ERROR, "%s\n", buf);
        DBG_ERROR("%s\n", buf);
        return false;
    }

    if (data) {
        if (data != (char *) packet + (int) sizeof(cmd_pkt_t)) {
            data_hexdump(bytes, byteslen);
            snprintf(buf, sizeof(buf), "BAD PACKET (data pointer points to incorrect space)");
            if (errormsg && errmsgsize > 0) {
                strncpy(errormsg, buf, errmsgsize - 1);
            }
            DBG_DEBUG("%s\n", buf);
            return false;
        }
    }

    DBG_TRACE("OK (header: %d, bytes: %d, total size: %d)\n",
              (int) sizeof(cmd_pkt_hdr_t), datalen, pkt_size);
    return true;
}

//---------------------------------------------------------
void *cmd_pkt_ptr(const cmd_pkt_t *packet)
{
    assert(packet != NULL);
    return (char *) packet;
}

//---------------------------------------------------------
const cmd_pkt_hdr_t *cmd_pkt_header(const cmd_pkt_t *packet)
{
    assert(packet != NULL);
    return (cmd_pkt_hdr_t *) packet;
}

//---------------------------------------------------------
void cmd_pkt_dbg_print(const cmd_pkt_t *packet)
{
    if (debug_level <= 4)
        return;

    size_t pktsize = packet->header.pckt_size;
    const char *pkt = cmd_pkt_ptr(packet);
    if (!pkt) {
        DBG_VERBOSE("just no pkt\n");
        return;
    }

    data_hexdump((char *) packet, pktsize);

    const cmd_pkt_hdr_t *hdr = cmd_pkt_header(packet);
    DBG_VERBOSE("sign:     0x%X%X%X%X %c%c%c%c\n", hdr->sign[0], hdr->sign[1], hdr->sign[2], hdr->sign[3], hdr->sign[0],
                hdr->sign[1], hdr->sign[2], hdr->sign[3]);
    DBG_VERBOSE("ver:      0x%02X\n", hdr->ver);
    DBG_VERBOSE("hdr size: %d\n", ntohl(hdr->hdr_size));
    DBG_VERBOSE("data len: %d\n", ntohl(hdr->data_len));
    DBG_VERBOSE("pkt_size: %d\n", ntohl(hdr->pckt_size));
    DBG_VERBOSE("error:    %d\n", hdr->errcode);
    DBG_VERBOSE("mark:     %c\n", hdr->mark);
    DBG_VERBOSE("cmd:      %u (%s)\n", packet->cmd, cmd_pkt_cmd_string(packet->cmd));
    DBG_VERBOSE("value:    0x%016llX\n", packet->value);

    uint32_t datalen;
    const char *data = cmd_pkt_data(packet, &datalen);
    if (datalen > 0) {
        DBG_VERBOSE("data %d bytes: \n", datalen);
        for (uint32_t i = 0; i < datalen; i++) {
            char ch = data[i];
            printf("%c", (isascii(ch) ? ch : '.'));
        }
        puts("");
    }
}

// //---------------------------------------------------------
// const char *packet_str_error(int err)
// {
//     if (err == PKT_OK)
//         return "success";
//     if (err == PKT_WRONG)
//         return "wrong format";
//     if (err == PKT_CHECK_ERROR)
//         return "check error";
//     if (err == PKT_SEND_ERROR)
//         return "send error";
//     if (err == PKT_RECV_ERROR)
//         return "receive error";
//     return "unknown error";
// }

//---------------------------------------------------------
const char *cmd_pkt_cmd_string(pckt_cmd_t cmd)
{
    if (cmd == CMD_NONE)
        return "NONE";
    if (cmd == CMD_MESG)
        return "MSG";
    if (cmd == CMD_PING)
        return "PING";
    if (cmd == CMD_PONG)
        return "PONG";
    if (cmd == CMD_GET_DPT_DELAY)
        return "GET_DPT_DELAY";
    if (cmd == CMD_SET_DPT_DELAY)
        return "SET_DPT_DELAY";
    if (cmd == CMD_GET_CH_SWAP)
        return "CMD_GET_CH_SWAP";
    if (cmd == CMD_SET_CH_SWAP)
        return "CMD_SET_CH_SWAP";
    if (cmd == CMD_READ_REG)
        return "READ-REG";
    if (cmd == CMD_WRITE_REG)
        return "WRITE-REG";
    return "UNK";
}

//---------------------------------------------------------
/// Just print data in hex form
/// @param[in] data - byte sequence
/// @param[in] datalen - length of sequence
///
void data_hexdump(const char *data, size_t datalen)
{
    if (debug_level < 5) {
        return;
    }

    if (!data) {
        DBG_VERBOSE("[%d] data: 0x%08x. skip", debug_level, (uintptr_t) data);
        return;
    }

    DBG_VERBOSE("%d bytes:", datalen);
    printf("0   : ");
    for (size_t i = 0; i < datalen; i++) {
        if (i > 0 && (i % 16) == 0) {
            printf("\n%-4d: ", i);
        }
        printf("%02X ", (unsigned char) data[i]);
    }
    puts("");
}
