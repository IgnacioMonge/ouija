/* Application binding of persisted preferences to the in-memory directory. */
#ifndef OUIJA_ROSTER_PREFS_H
#define OUIJA_ROSTER_PREFS_H
#include "abi.h"
void roster_restore_slot(uint8_t slot) __z88dk_fastcall;
void roster_refresh_saved(void);
uint8_t roster_save_favorite(uint8_t slot, uint8_t on) __z88dk_callee;
uint8_t roster_save_block(uint8_t slot, uint8_t on) __z88dk_callee;
#endif
