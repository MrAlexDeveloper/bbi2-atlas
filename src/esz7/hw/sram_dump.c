//
// Created by LAV on 01.12.2026.
//


#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "dbg.h"
#include "sram.h"
#include "sram_dump.h"

static bool m_do_dump = false;

//---------------------------------------------------------
static char sram_dump_fn[8][32] = {0};
static int sram_dump_fd[8];
static int sram_dump_recs = 0;
static int SRAM_DUMP_MAX_RECS = 10;

//---------------------------------------------------------
bool sram_do_dump()
{
    return m_do_dump;
}

//---------------------------------------------------------
void sram_set_do_dump(bool status)
{
    m_do_dump = status;
}

//---------------------------------------------------------
void sram_dump_close()
{
    for (int i = 0; i < 8; i++) {
        if (sram_dump_fd[i] > -1) {
            close(sram_dump_fd[i]);
        }
        sram_dump_fd[i] = -1;
    }
}

//---------------------------------------------------------
bool sram_dump_create()
{
    if (!m_do_dump) {
        return true;
    }

    if (sram_dump_recs > SRAM_DUMP_MAX_RECS) {
        return true;
    }

    // open files
    if (sram_dump_fn[0][0] == 0) {
        sram_dump_recs = 0;
        memset(sram_dump_fn, 0, sizeof(sram_dump_fn));
        memset(sram_dump_fd, -1, sizeof(sram_dump_fd));
        int idx = 0;
        for (int i = 0; i < sram_total_channels(); i++) {
            // if (cfg()->test_channel > 0 && (i + 1) != cfg()->test_channel) {
            //     continue;
            // }
            snprintf(sram_dump_fn[idx], sizeof(sram_dump_fn[0]), "dump-sram%d-b1.dump", i + 1);
            snprintf(sram_dump_fn[idx + 1], sizeof(sram_dump_fn[0]), "dump-sram%d-b2.dump", i + 1);
            idx += 2;
        }

        for (int i = 0; i < sram_total_channels(); i++) {
            if (sram_dump_fn[i][0] != 0 && sram_dump_fd[i] == -1) {
                sram_dump_fd[i] = open(sram_dump_fn[i], O_CREAT | O_TRUNC | O_WRONLY, 0600);
                if (sram_dump_fd[i] == -1) {
                    DBG_DEBUG("ERROR: can't create file %s (%s)\n", sram_dump_fn[i], strerror(errno));
                    m_do_dump = 0;
                    return false;
                }
            }
        }
    }
    sram_dump_recs++;

    for (int i = 0; i < sram_total_channels(); i++) {
        //lseek(f_d[i], 0, SEEK_SET);
        int idx = i * 2;
        if (sram_dump_fd[idx] == -1) {
            continue;
        }
        write(sram_dump_fd[idx], sram()->mem[i]->bundle[0].recs, sizeof(sram()->mem[i]->bundle[0].recs));
        write(sram_dump_fd[idx], "\r\n\r\n", 4);
        idx++;
        write(sram_dump_fd[idx], sram()->mem[i]->bundle[1].recs, sizeof(sram()->mem[i]->bundle[0].recs));
        write(sram_dump_fd[idx], "\r\n\r\n", 4);
    }

    return true;
}
