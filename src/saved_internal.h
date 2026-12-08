/* Shared saved-list state between resident saved.c and overlay saved_io.c; GPL-2.0-only. */
#ifndef OUIJA_SAVED_INTERNAL_H
#define OUIJA_SAVED_INTERNAL_H
#include "saved.h"

#define LIST_BYTES SAVED_LIST_BYTES
#define SUM_AT (LIST_BYTES - 1u)
#define LIST_AT(l) (MEMORY_LISTS_AT + ((l) ? LIST_BYTES : 0u))
#define ENTRY_AT(l, i) (LIST_AT(l) + 4u + (i) * 8u)
uint8_t *saved_ready_flags(void);
SavedConfig *saved_config_data(void);
void saved_cache_friend(uint8_t index, const char *name) __z88dk_callee;
void saved_clear_friend_cache(void);
#endif
