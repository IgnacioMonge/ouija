/* Application binding of persisted preferences to the in-memory directory. */
#ifndef OUIJA_ROSTER_PREFS_H
#define OUIJA_ROSTER_PREFS_H
#include "abi.h"
void roster_restore_slot(uint8_t slot) __z88dk_fastcall;
void roster_refresh_saved(void);
uint8_t roster_remember_friend(uint8_t slot) __z88dk_fastcall;
/* Saves return 1 when stored, 0 when not, or ROSTER_UNVERIFIED when the list file could not be
   read back and the list stays read-only until the next connection. remove_saved returns 0 for
   no entry, 1 when not changed, ROSTER_UNVERIFIED, or 3 / 4 once removed (4: a live slot changed). */
#define ROSTER_UNVERIFIED 2
uint8_t roster_save_favorite(uint8_t slot, uint8_t on) __z88dk_callee;
uint8_t roster_save_block(uint8_t slot, uint8_t on) __z88dk_callee;
uint8_t roster_remove_saved(uint8_t list, uint8_t index) __z88dk_callee;
#endif
