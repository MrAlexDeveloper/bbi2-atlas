/**
  \file   cfg.h
  \author Aleksey Lekhtin
  \date   Apr 05, 2024
  \brief  Config variables
*/

#ifndef CONFIG__H_
#define CONFIG__H_

#include <stdbool.h>

#include "cfg_t.h"

#define NS_100US (1000*100)
#define NS_1MS   (1000*1000*1)
#define NS_10MS  (1000*1000*10)
#define NS_50MS  (1000*1000*50)
#define NS_100MS (1000*1000*100)
#define NS_200MS (1000*1000*200)
#define NS_500MS (1000*1000*500)
#define NS_1SEC  (1000*1000*1000)

#define DEF_CMD_PORT 8100

#define DEF_ATLAS_SERNO_FNAME ".serno_atlas"
#define DEF_ATLAS_SERNO       "ATLAS000"
#define DEF_ATLAS_PORT 16000

#define DEF_WITS_SERNO       "W0000"
#define DEF_WITS_PORT 5005

cfg_t *cfg();

void cfg_get_app_path(int ac, char *av[]);
bool cfg_read();
void cfg_check_defaults();
void parse_help_options(int ac, char *av[]);
bool parse_options(int ac, char *av[]);
bool cfg_save_work_status();
void cfg_print_configuration();
const char *version();

#endif // CONFIG__H_
