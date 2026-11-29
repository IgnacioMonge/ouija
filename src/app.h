/* Application composition, user actions and taboption callbacks. GPL-2.0-only. */
#ifndef OUIJA_APP_H
#define OUIJA_APP_H
#include "abi.h"

void app_init(void);
void app_key(uint8_t key) __z88dk_fastcall;
void app_tick(void);
void app_pump(void);
void app_connect(void);
/* Called during startup, with the connection's borrowed scratch. */
uint8_t app_prepare_storage(char *scratch) __z88dk_fastcall;
/* Resident taboption callbacks retain the shared UI controls. Binary options act on the
   live state, which their label shows when the menu opens. */
void app_menu_favorite(void); /* ADDFAV | REMFAV */
void app_menu_block(void);    /* BLOCK | UNBLCK */
void app_menu_forget(void);
void app_menu_clear(void);
void app_menu_filter(void);   /* FAVS | ALL */
/* STATUS owns the connection: a state chosen offline connects with it. */
void app_menu_state_online(void); /* ONLINE | DISCNT */
void app_menu_state_away(void);
void app_menu_state_busy(void);
void app_menu_theme1(void);
void app_menu_theme2(void);
void app_menu_theme3(void);
void app_menu_theme4(void);
void app_menu_config(void);
void app_menu_about(void);
void app_menu_help(void);
void app_menu_open(void); /* LIVE: keys only since T-25 */
#endif
