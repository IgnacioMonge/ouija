/* Copyright (C) 2026 M. Ignacio Monge Garcia; GPL-2.0-only. */
#include "ui.h"
#include "frame.h"
#include "app.h"
#include "net.h"
#include "memory.h"
#include <intrinsic.h>

/* Before drawing the frame, the catalogue is directly readable in Spectrum RAM. */
#define NOTICE_ADDRESS(name) (MEMORY_COLD_LOAD + MESSAGE_##name * MESSAGE_BYTES)

void main(void)
{
    uint8_t cartridge;
    intrinsic_di();
    /* Boot errors use only the last two rows: retain the loader's cold block for retry. ENTER
       finds a cartridge that was not answering; missing pages need a power cycle and say so. */
    while (!(cartridge = net_cartridge()) || !memory_boot()) {
        ui_boot_error((const char *)(cartridge ? NOTICE_ADDRESS(BOOT_NO_SRAM) : NOTICE_ADDRESS(BOOT_NO_CART)));
        do { frame_wait(); } while (read_key() != 13);
    }
    app_init();
    app_connect();
    for (;;) {
        uint8_t key;
        frame_wait();
        app_pump();
        key = read_key();
        if (key) app_key(key);
        if (key_down()) net_defer();  /* keys first: the lobby waits while one is down */
    }
}
