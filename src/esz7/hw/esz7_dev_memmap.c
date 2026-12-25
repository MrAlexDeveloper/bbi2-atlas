/**
  \file   esz7_dev_memmap.c
  \author Aleksey Lekhtin
  \date   Apr 11 2024
  \brief  Mapping register memory to application user space.
 */

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "adc.h"
#include "dbg.h"
#include "esz7_dev_enc.h"
#include "esz7_dev.h"
#include "esz7_dev_regs.h"
#include "log.h"
#include "sram.h"

//---------------------------------------------------------
static bool esz7_dev_memmap_regs()
{
    esz7_dev_cfg()->mem.reg_mem_map = NULL;

    const int memfd = open("/dev/mem", O_RDWR | O_SYNC);
    if (memfd == -1) {
        LOG(FATAL, "can't open /dev/mem (%s)\n", strerror(errno));
        DBG_ERROR("ERROR: can't open /dev/mem (%s)\n", strerror(errno));
        return false;
    }

    void *mem_map = mmap(0, ESZ7_ADDR_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, memfd, ESZ7_ADDR);
    if (mem_map == MAP_FAILED) {
        LOG(FATAL, "%p mapping failed (%s)\n", (void *) ESZ7_ADDR, strerror(errno));
        DBG_ERROR("ERROR: %p mapping failed (%s)\n", (void *) ESZ7_ADDR, strerror(errno));
        close(memfd);
        return false;
    }
    DBG_TRACE("%p mapped to %p, /dev/mem fd:%d\n", (void *) ESZ7_ADDR, mem_map, memfd);
    esz7_dev_cfg()->mem.reg_mem_map = mem_map;
    close(memfd);
    esz7_dev_setup_registers_address(esz7_dev_cfg()->mem.reg_mem_map);
    esz7_dev_setup_enc_addr(esz7_dev_cfg()->mem.reg_mem_map);
    return true;
}

//-------------------------------------------------------
static bool esz7_dev_unmap_regs()
{
    bool ret = true; // success assumed
    if (esz7_dev_cfg()->mem.reg_mem_map) {
        DBG_VERBOSE("mem_map: %p\n", esz7_dev_cfg()->mem.reg_mem_map);
        if (munmap(esz7_dev_cfg()->mem.reg_mem_map, ESZ7_ADDR_SIZE) == -1) {
            LOG(ERROR, "%p unmapping falseed (%s)\n", esz7_dev_cfg()->mem.reg_mem_map, strerror(errno));
            DBG_ERROR("%p unmapping falseed (%s)\n", esz7_dev_cfg()->mem.reg_mem_map, strerror(errno));
            ret = false;
        }
        esz7_dev_cfg()->mem.reg_mem_map = NULL;
    }
    esz7_dev_clear_registers_address();
    esz7_dev_clear_enc_addr();
    return ret;
}

//---------------------------------------------------------
static bool esz7_dev_unmap_sram()
{
    int ret = true; // success assumed
    for (int i = 0; i < sram_total_channels(); i++) {
        if (esz7_dev_cfg()->mem.sram_map[i]) {
            DBG_VERBOSE("mem.sram_map: %p\n", esz7_dev_cfg()->mem.sram_map[i]);
            if (munmap(esz7_dev_cfg()->mem.sram_map[i], sram_mem_size()) == -1) {
                LOG(ERROR, "%p unmapping failed (%s)\n", esz7_dev_cfg()->mem.sram_map[i], strerror(errno));
                DBG_ERROR("%p unmapping failed (%s)\n", esz7_dev_cfg()->mem.sram_map[i], strerror(errno));
                ret = false;
            }
            esz7_dev_cfg()->mem.sram_map[i] = NULL;
        }
    }
    sram_clear_reg_addr();
    return ret;
}

//---------------------------------------------------------
static bool esz7_dev_memmap_sram(void)
{
    memset(esz7_dev_cfg()->mem.sram_map, 0, sizeof(esz7_dev_cfg()->mem.sram_map));

    const int mem_fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (mem_fd == -1) {
        LOG(FATAL, "can't open /dev/mem (%s)\n", strerror(errno));
        DBG_ERROR("ERROR: can't open /dev/mem (%s)\n", strerror(errno));
        return false;
    }

    const size_t map_size = sram_mem_size(); // >= 0x2000 (by 4096)
    const int total_ch = sram_total_channels();

    for (int i = 0; i < total_ch; i++) {
        const int channel = i + 1;
        const off_t phys_addr = (off_t)sram_addr(channel);

        void *mem_map = mmap(NULL, map_size, PROT_READ | PROT_WRITE, MAP_SHARED, mem_fd, phys_addr);
        if (mem_map == MAP_FAILED) {
            LOG(ERROR, "0x%X mapping failed (%s)\n", (uint32_t)phys_addr, strerror(errno));
            DBG_ERROR("ERROR: 0x%X mapping failed (%s)\n", (uint32_t)phys_addr, strerror(errno));
            close(mem_fd);
            esz7_dev_unmap_sram();
            return false;
        }

        esz7_dev_cfg()->mem.sram_map[i] = mem_map;
        DBG_TRACE("0x%X mapped to %p\n", (uint32_t)phys_addr, mem_map);
    }
    close(mem_fd);
    sram_setup_reg_addr(&esz7_dev_cfg()->mem);
    return true;
}

//---------------------------------------------------------
void esz7_dev_unmemmap()
{
    esz7_dev_unmap_regs();
    esz7_dev_unmap_sram();
}

//---------------------------------------------------------
bool esz7_dev_memmap()
{
    if (!esz7_dev_memmap_regs()) {
        return false;
    }
    if (!esz7_dev_memmap_sram()) {
        return false;
    }
    return true;
}
