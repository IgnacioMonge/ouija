/* Memoria: the only layer that pages. Data layers copy records in and out of their region;
   nothing outside memory.c and memory.asm selects a page or reads the window. GPL-2.0-only. */
#ifndef OUIJA_MEMORY_H
#define OUIJA_MEMORY_H
#include "memory_map.h"

/* Reserves one SRAM page per region; 0 when the cartridge has none left. */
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
/* Optional per-chat SRAM mirror. READ/WRITE copy a full history row; INVALIDATE marks
   one row unavailable; RESET drops the chat's mirror. Only WRITE reserves a page.
   Returns 0 without copying when no optional page is available. */
enum { MEMORY_HISTORY_READ, MEMORY_HISTORY_WRITE, MEMORY_HISTORY_INVALIDATE, MEMORY_HISTORY_RESET };
uint8_t memory_history(uint16_t key, void *record, uint8_t mode) __z88dk_callee;
#endif
