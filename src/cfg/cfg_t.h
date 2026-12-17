/**
  \file   cfg_t.h
  \author Aleksey Lekhtin
  \date   Apr 05, 2024
  \brief  Config variables
*/

#ifndef CONFIG_STRUCT__H_
#define CONFIG_STRUCT__H_

#include "esz7_dev_t.h"
#include "socket_t.h"

typedef enum TEST_MODE
{
    TEST_NONE = (uint8_t)0,
    TEST1,
    TEST2,
    TEST3,
    PRINT_CFG
} TEST_MODE;

typedef enum decimal_delimiter_t
{
    DECIMAL_DOT = (uint8_t) 0,
    DECIMAL_COMMA
} decimal_delimiter_t;

///// typedef struct mem_cfg_t
///// {
/////     int reg_mem_fd;
/////     void *reg_mem_map;
/////     int sram_fd[4];
/////     void *sram_map[4];
///// } mem_cfg_t;
/////
///// typedef struct adc_cfg_t
///// {
/////     uint32_t fpgafreq; // Gz
/////     uint8_t reg_mode0;
/////     uint8_t reg_mode1;
/////     uint8_t reg_mode3;
/////     uint8_t reg_mode4;
/////     uint8_t reg_ref;
/////     uint32_t scanperiod; // ticks until fpgafreq above zero
/////     //
/////     double ref;         // reference voltage
/////     double scale;       // scale coefficient to reference
/////     //
/////     bool use_negative;
///// } adc_cfg_t;

typedef struct host_t
{
    char name[64];
    uint16_t port1;
    uint16_t port2;
    socket_t sock1;
    socket_t sock2;
    char status1[128];
    char status2[128];
} host_t;

typedef struct cfg_t
{
    char args[128];
    char appname[64];
    char appdir[256];
    char telemetry_dir[256];
    char logfname[256];

    decimal_delimiter_t decimal;
    char locale[64];   // en_US ru_RU ...
    char lang_cli[64]; // en ru
    char lang_srv[64]; // en ru
    char rawfname[256];
    char sts_fname[512];
    int test_channel;
    int do_dump;
    int shortmsg; // 0 - noisy message, 1 - short message
    uint32_t test_scanperiod;
    TEST_MODE test_mode;

    // esz7 and ADC resources
    int cmd_port;
    mem_cfg_t mem;
    esz7_dev_cfg_t esz7_dev;
    bool use_negative;

    // Atlas mode data
    char serno[11];
    host_t atlas_host[3];
    int atlas_timeshift;
    int atlas_proto_ver;

    int dpt_delay;        // Dual Pressure Transducer
    bool swap_channels12; // some hardware conditions (C# decoder)

} cfg_t;

#endif // CONFIG_STRUCT__H_
