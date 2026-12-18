include_directories(
        src
        src/atlas
        src/cfg
        src/core
        src/dbg
        src/esz7
        src/esz7/hw
        src/esz7_pkt
        src/heartbeat
        src/misc
        src/sig
        src/socket
        src/wits
)

set(SOURCES
        src/main.c
        src/ver.c
        src/ver.h

        src/atlas/atlas.c
        src/atlas/atlas.h
        src/atlas/atlas_packet.c
        src/atlas/atlas_packet.h
        src/atlas/atlas_packet_t.h
        src/atlas/atlas_socket.c
        src/atlas/atlas_socket.h

        src/cfg/cfg.c
        src/cfg/cfg.h
        src/cfg/cfg_t.h

        src/esz7/adc_epoll_t.h
        src/esz7/adc_epoll.h
        src/esz7/adc_epoll.c
        src/esz7/esz7.h
        src/esz7/esz7.c

        src/esz7/hw/adc_t.h
        src/esz7/hw/adc.h
        src/esz7/hw/adc.c
        src/esz7/hw/esz7_dev_t.h
        src/esz7/hw/crc_ads125h01.h
        src/esz7/hw/crc_ads125h01.c
        src/esz7/hw/esz7_dev_enc_t.h
        src/esz7/hw/esz7_dev_enc.h
        src/esz7/hw/esz7_dev_enc.c
        src/esz7/hw/esz7_dev.c
        src/esz7/hw/esz7_dev_memmap.c
        src/esz7/hw/esz7_dev_regs.h
        src/esz7/hw/esz7_dev_t.h
        src/esz7/hw/sram_t.h
        src/esz7/hw/sram.h
        src/esz7/hw/sram.c
        src/esz7/hw/sram_dump.c
        src/esz7/hw/sram_dump.h

        src/esz7_pkt/cmd_pkt.c
        src/esz7_pkt/cmd_pkt.h
        src/esz7_pkt/cmd_pkt_t.h

        src/dbg/dbg.c
        src/dbg/dbg.h
        src/dbg/log.h
        src/dbg/log.c

        src/heartbeat/heartbeat.h
        src/heartbeat/heartbeat.c

        src/misc/hwclock.c
        src/misc/hwclock.h
        src/misc/utils.c
        src/misc/utils.h
        #src/misc/wsa.c
        #src/misc/wsa.h

        src/core/core.c
        src/core/core.h
        src/core/cmd.c

        src/sig/sig.c
        src/sig/sig.h

        src/socket/socket.c
        src/socket/socket.h
        src/socket/socket_t.h

        src/wits/wits.c
        src/wits/wits.h
        src/wits/wits_t.h
        src/wits/wits_packet.c
)
