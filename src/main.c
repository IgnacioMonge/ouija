/* Copyright (C) 2026 M. Ignacio Monge Garcia; GPL-2.0-only. */
#include "ui.h"
#include "frame.h"
#include "app.h"
#include <intrinsic.h>

void main(void)
{
    intrinsic_di();
    app_init();
    app_connect();
    for (;;) {
        uint8_t key;
        frame_wait();
        app_pump();
        key = read_key();
        if (key) app_key(key);
    }
}
