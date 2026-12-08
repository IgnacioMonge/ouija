/* Application composition and user actions. GPL-2.0-only. */
#ifndef OUIJA_APP_H
#define OUIJA_APP_H
#include "abi.h"

void app_init(void);
void app_key(uint8_t key) __z88dk_fastcall;
/* A UI_ACTION_* the menu returned. Binary options act on the live state, which their
   label shows when the menu opens; STATUS owns the connection. */
void app_action(uint8_t action) __z88dk_fastcall;
void app_tick(void);
void app_pump(void);
/* Draws what network events left pending; app_pump calls it once per frame. */
void app_flush(void);
void app_connect(void);
/* Called during startup, with the connection's borrowed scratch. */
uint8_t app_prepare_storage(void);
/* 1 publishes the alias, 0 reports a failed save, 2 means XFS could not verify publication. */
uint8_t app_store_name(const char *text) __z88dk_fastcall;
#endif
