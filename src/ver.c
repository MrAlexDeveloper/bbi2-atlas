/**
    \file   ver.c
    \author Aleksey Lekhtin
    \date   April 5, 2024
    \brief  The version
*/

#include "ver.h"

/**
 * Вывод версии
 */
const char *version(void)
{
    return APP_NAME " Ver. " VER_NUM " " VER_DATE " [built " __DATE__ " " __TIME__ "]";
}
