/* Memoria: the only layer that pages. Data layers copy records in and out of their region;
   nothing outside memory.c and memory.asm selects a page or reads the window. GPL-2.0-only. */
#ifndef OUIJA_MEMORY_H
#define OUIJA_MEMORY_H
#include "memory_map.h"

/* Reserves the pages the loader did not: 0 when the cartridge lacks any of the 18. */
uint8_t memory_init(void);
/* At start, with the cartridge present and before anything draws: reserve the pages and copy
   the cold block from MEMORY_COLD_LOAD. On 0 retain that block for a later retry; no UI yet. */
uint8_t memory_boot(void);
/* A MSG() reference's text, borrowed until the next call; any other pointer comes back as is. */
const char *memory_text(const char *text) __z88dk_fastcall;
/* ZX0 data at offset in the assets page, expanded to target (outside $2000-$2FFF). */
void memory_unpack(uint16_t offset, void *target) __z88dk_callee;
/* A copy outside its region, or of no bytes, does nothing. */
void memory_read(uint8_t region, uint16_t offset, void *to, uint16_t length) __z88dk_callee;
void memory_write(uint8_t region, uint16_t offset, const void *from, uint16_t length) __z88dk_callee;
/* Find a packed eight-byte key in saved list 0 or 1. SAVED_LIMIT means absent. */
uint8_t memory_find_key(uint8_t list, const uint8_t *key) __z88dk_callee;
/* Compare all 32 packed entries to their read-back copy while paging once. */
uint8_t memory_list_matches(uint8_t list, const uint8_t *entries) __z88dk_callee;
/* A chat's history, HISTORY_ROWS rows to its page. row is HISTORY_LINE_BYTES: kind, a space,
   up to CHAT_WIDTH characters, NUL. WRITE packs it into the row's record and READ unpacks it.
   The space is not stored, and the text keeps six bits a character: lower case reads back as
   upper case and ` { | } ~ as @ [ \ ] ^. The caller checks what it writes. 0 past the last key,
   without the page, or reading a record whose length is no row's; a record never written may
   read as anything. */
enum { MEMORY_HISTORY_READ, MEMORY_HISTORY_WRITE };
uint8_t memory_history(uint16_t key, char *row, uint8_t mode) __z88dk_callee;
#endif
