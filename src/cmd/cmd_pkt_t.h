/**
  \file   cmd_pkt_t.h
  \author Aleksey Lekhtin
  \date   Jan 27, 2025
  \brief  The packet structure
*/

#ifndef ESZ7_PACKET_STRUCT__H_
#define ESZ7_PACKET_STRUCT__H_

#include <assert.h>
#include <stdint.h>

#define PKT_SIGN "ESZ7CMD"
#define PKT_VER 0x01

typedef enum pckt_error_t
{
    PKT_OK = (uint8_t) 0,
    PKT_WRONG,
    PKT_CHECK_ERROR,
    PKT_SEND_ERROR,
    PKT_RECV_ERROR,
} pckt_error_t;

typedef enum pckt_cmd_t
{
    CMD_NONE = (uint8_t)0,
    CMD_MESG,
    CMD_PING,
    CMD_PONG,
    CMD_GET_DPT_DELAY,
    CMD_SET_DPT_DELAY,
    CMD_GET_CH_SWAP,
    CMD_SET_CH_SWAP,
    CMD_READ_REG,
    CMD_WRITE_REG,
} pckt_cmd_t;

/**
 * Header of the packet being sent.
 */
typedef struct __attribute__((packed, aligned(1))) cmd_pkt_hdr_t
{
    uint8_t      sign[8];
    uint8_t      ver;
    uint32_t     hdr_size;       // должен совпадать с sizeof(esz7_pkt_hdr_t)
    uint32_t     data_len;       // размер данных, "снизу" esz7_pkt_t (если есть)
    uint32_t     pckt_size;      // сумма: hdr_size + data_len + (sizeof(esz7_pkt_t) - sizeof(esz7_pkt_hdr_t))
    uint8_t      errcode;        // error code if data is not valid
    uint8_t      reserv[40];
    uint8_t      mark;
    uint8_t      zero;
} cmd_pkt_hdr_t;

static_assert(sizeof(cmd_pkt_hdr_t) == 64, "Wrong packet header size. ");

typedef struct __attribute__((packed, aligned(1))) cmd_pkt_t
{
    cmd_pkt_hdr_t  header;
    uint8_t        cmd;
    uint64_t       value;
    uint32_t       reserv1;
    uint32_t       reserv2;
    uint32_t       reserv3;
    uint32_t       reserv4;
    // any data bytes followed by esz7_pkt_t with length in esz7_pkt_hdr_t::data_len
} cmd_pkt_t;

static_assert(sizeof(cmd_pkt_t) == 89, "Wrong command packet size. ");

#endif // ESZ7_PACKET_STRUCT__H_
