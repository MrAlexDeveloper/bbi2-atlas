//
// Created by LAV on 12.11.2026.
//

#include <stdio.h>

#include "hexdump.h"

#include <ctype.h>

//---------------------------------------------------------
void print_hexdump1(const char *data, const size_t datalen)
{
    if (!data) {
        printf("no data\n");
        return;
    }

    printf("0   : ");
    for (size_t i = 0; i < datalen; i++) {
        if (i > 0) {
            if ((i % 32) == 0) {
                printf("\n%-4d: ", i);
            } else if ((i % 16) == 0) {
                printf("  ");
            }
        }
        printf("%02X ", (unsigned char)data[i]);
    }
    puts("");
}

//---------------------------------------------------------
static void print_symbols(const char *data, const int len)
{
    putchar(' ');
    const char *ptr = data;
    for (int i = 0; i < len; i++) {
        printf("%c", isprint((unsigned char)*ptr) ? *ptr : '.');
        ++ptr;
    }
}

//---------------------------------------------------------
void print_hexdump0(const char *data, const size_t datalen)
{
    if (!data) {
        printf("no data\n");
        return;
    }

    printf("0   : ");
    int i = 0;
    for (;i < (int)datalen; i++) {
        if (i > 0) {
            if ((i % 32) == 0) {
                print_symbols(data + i - 32, 32);
                printf("\n%-4d: ", i);
            } else if ((i % 16) == 0) {
                printf("  ");
            }
        }
        printf("%02X ", (unsigned char)data[i]);
    }
    int tail = (i % 32);
    if (tail != 0) {
        print_symbols(data + datalen - tail, tail);
    }
    puts("");
}

//---------------------------------------------------------
void print_hexdump(const char *data, const size_t datalen)
{
    printf("hexdump: %d bytes:\n", datalen);
    print_hexdump0(data, datalen);
}
