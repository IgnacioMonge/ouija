/* Persistent preferences keyed by the serial reported by MATCH. GPL-2.0-only. */
#ifndef OUIJA_SAVED_H
#define OUIJA_SAVED_H
#include "storage_read.h"

/* Both lists are read and checked before return. */
uint8_t saved_load_all(void);
uint8_t saved_is_favorite(const char *serial) __z88dk_fastcall;
uint8_t saved_is_blocked(const char *serial) __z88dk_fastcall;
/* Edits return 1 when the file has the change, 0 when it has not, or this when it could not be
   read back as the old or intended list: it stays read-only, as last known, until saved_load_all. */
#define SAVED_LIST_UNVERIFIED 2
uint8_t saved_set_favorite(const char *serial, uint8_t on) __z88dk_callee;
uint8_t saved_set_blocked(const char *serial, uint8_t on) __z88dk_callee;
uint8_t saved_remove(uint8_t list, uint8_t index) __z88dk_callee;
#endif
