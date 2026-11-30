/* Copyright (C) 2026 M. Ignacio Monge Garcia; GPL-2.0-only. */
#include "ui.h"
#include "frame.h"
#include "app.h"
#include "net.h"
#include "memory.h"
#include <intrinsic.h>

void main(void)
{
    intrinsic_di();
    /* Before anything draws: the loader left the cold page's TAP block on the screen. */
    if (net_cartridge()) (void)memory_boot();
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
