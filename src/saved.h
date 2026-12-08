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
typedef struct {
    uint8_t sound_mask;
    int8_t utc_hours;
    uint8_t theme;
    uint8_t startup;
    uint8_t filter;
    uint8_t hide_logo; /* Zero shows the startup logo; OZC2 flag bit 5 hides it. */
} SavedConfig;

const SavedConfig *saved_config(void);
uint8_t saved_load_config(void);
/* The alias is borrowed from the storage scratch until the next storage operation. */
const char *saved_load_name(void);
/* Last display name for this favourite slot, borrowed from the same scratch. */
const char *saved_friend_name(uint8_t index) __z88dk_fastcall;
/* Resident lookup of validated names loaded this session; no disk/overlay access. Borrowed
   until the next entry or cached-name lookup; shares saved_entry's text buffer. */
const char *saved_cached_friend(const char *serial) __z88dk_fastcall;
uint8_t saved_store_friend(const char *serial, const char *name) __z88dk_callee;
uint8_t saved_store_name(const char *text) __z88dk_fastcall;
/* Name/config saves also return SAVED_LIST_UNVERIFIED when publication cannot be checked. */
uint8_t saved_save_config(const SavedConfig *cfg) __z88dk_fastcall;
#endif
