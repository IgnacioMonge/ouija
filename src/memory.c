/* Memoria: SRAM regions behind two copies. Copyright (C) 2026 M. Ignacio Monge Garcia;
   GPL-2.0-only. */
#include "memory.h"
#include <string.h>

OUIJA_STATIC_ASSERT(directory_fits_page, MEMORY_DIRECTORY_BYTES <= MEMORY_PAGE_BYTES);
OUIJA_STATIC_ASSERT(drafts_fit_page, MEMORY_DRAFTS_BYTES <= MEMORY_PAGE_BYTES);
OUIJA_STATIC_ASSERT(lists_fit_page, MEMORY_LISTS_BYTES <= MEMORY_PAGE_BYTES);
OUIJA_STATIC_ASSERT(saved_search_layout, MEMORY_LISTS == 2 && SAVED_LIMIT == 32 && SAVED_LIST_BYTES == 261);
OUIJA_STATIC_ASSERT(catalog_fits_page, MEMORY_CATALOG_BYTES < MEMORY_PAGE_BYTES);
OUIJA_STATIC_ASSERT(assets_fit_page, MEMORY_ASSETS_BYTES <= MEMORY_PAGE_BYTES);
OUIJA_STATIC_ASSERT(overlay_fits_page, OVERLAY_SLOT_BYTES <= MEMORY_PAGE_BYTES);
OUIJA_STATIC_ASSERT(references_small, MESSAGE_COUNT < MESSAGE_REFERENCE_END);
OUIJA_STATIC_ASSERT(history_page_layout, HISTORY_ROWS == 64 && HISTORY_ROWS * HISTORY_ROW_BYTES == MEMORY_PAGE_BYTES);
/* memory.asm repeats these values by hand: change both together. */
OUIJA_STATIC_ASSERT(memory_asm_mirror, MEMORY_WINDOW == 0x2000u && MEMORY_PAGE_BYTES == 4096u && MEMORY_OWNER == 0x4Fu &&
                    MEMORY_REGIONS == 8 && MEMORY_TOTAL_REGIONS == 24 && MEMORY_HISTORY == 8 && HISTORY_KEYS == 1024 &&
                    HISTORY_ROW_BYTES == 64u && OVERLAY_SLOT_BYTES == 3840u && OVL_MATCH_BSS_BYTES == 768u &&
                    MEMORY_OVL_FIRST == 5 && MEMORY_HISTORY_WRITE == 1 && MEMORY_HISTORY_INVALIDATE == 2 &&
                    MEMORY_HISTORY_RESET == 3);
static char line[MESSAGE_BYTES];

#ifdef OUIJA_HOST
static uint8_t history_full;
/* Host tests hold each region to its own size, so a stray record fails there. The cold page
   holds the catalogue from the start, as memory_boot leaves it on the cartridge. */
static const uint16_t region_bytes[MEMORY_REGIONS] = {
    MEMORY_DIRECTORY_BYTES, MEMORY_DRAFTS_BYTES, MEMORY_LISTS_BYTES,
    MEMORY_CATALOG_BYTES, MEMORY_ASSETS_BYTES, MEMORY_PAGE_BYTES, MEMORY_PAGE_BYTES, MEMORY_PAGE_BYTES
};
static uint8_t pages[MEMORY_TOTAL_REGIONS][MEMORY_PAGE_BYTES];
static uint8_t history_pages[MAX_CHATS];
#define MESSAGE_TEXT(name, text) text,
static const char *const catalog[] = {OUIJA_MESSAGES(MESSAGE_TEXT)};
uint8_t memory_init(void) { return 1; }
uint8_t memory_boot(void) { return 1; }
static uint8_t inside(uint8_t region, uint16_t offset, uint16_t length)
{
    uint16_t bytes = region < MEMORY_REGIONS ? region_bytes[region] : MEMORY_PAGE_BYTES;
    return region < MEMORY_TOTAL_REGIONS && length && offset < bytes && length <= bytes - offset;
}
void memory_read(uint8_t region, uint16_t offset, void *to, uint16_t length)
{
    if (inside(region, offset, length)) memcpy(to, pages[region] + offset, length);
}
void memory_write(uint8_t region, uint16_t offset, const void *from, uint16_t length)
{
    if (inside(region, offset, length)) memcpy(pages[region] + offset, from, length);
}
uint8_t memory_find_key(uint8_t list, const uint8_t *key)
{
    uint8_t i;
    if (list < 2) {
        const uint8_t *p = pages[MEMORY_LISTS] + list * SAVED_LIST_BYTES + 4;
        for (i = 0; i < SAVED_LIMIT; ++i, p += 8)
            if (!memcmp(p, key, 8)) return i;
    }
    return SAVED_LIMIT;
}
uint8_t memory_list_matches(uint8_t list, const uint8_t *entries)
{
    return list < 2 && !memcmp(pages[MEMORY_LISTS] + list * SAVED_LIST_BYTES + 4, entries, SAVED_LIMIT * 8u);
}
const char *memory_text(const char *text)
{
    uintptr_t ref = (uintptr_t)text;
    if (!ref || ref >= MESSAGE_REFERENCE_END) return text;
    if (ref > MESSAGE_COUNT) return "";
    strncpy(line, catalog[ref - 1], MESSAGE_BYTES - 1);
    return line;
}
void memory_unpack(uint16_t offset, void *target) { (void)offset; (void)target; }
static uint8_t history_page(uint8_t region, uint8_t mode)
{
    uint8_t *page = history_pages + region - MEMORY_HISTORY;
    if (!*page && mode == MEMORY_HISTORY_WRITE) {
        *page = 1;
        memset(pages[region], 1, MEMORY_PAGE_BYTES);
    } else if (*page && mode == MEMORY_HISTORY_RESET) memset(pages[region], 1, MEMORY_PAGE_BYTES);
    return *page;
}
uint8_t memory_history(uint16_t key, void *record, uint8_t mode)
{
    uint8_t region = MEMORY_HISTORY + (uint8_t)(key >> 6), invalid = 1;
    uint16_t offset = (key & (HISTORY_ROWS - 1u)) << 6;
    if (key >= HISTORY_KEYS || !history_page(region, mode)) return 0;
    if (mode == MEMORY_HISTORY_RESET) { history_full = 0; return 1; }
    if (mode == MEMORY_HISTORY_READ) memory_read(region, offset, record, HISTORY_ROW_BYTES);
    else memory_write(region, offset, mode == MEMORY_HISTORY_WRITE ? record : &invalid,
                      mode == MEMORY_HISTORY_WRITE ? HISTORY_ROW_BYTES : 1);
    return 1;
}
#else
/* memory.asm: memory_read and memory_write take their arguments into these and fall into
   memory_copy: one DI window, PAGEIN, PUSHPAGEB page, LDIR (or ZX0 when memory_writes is 2),
   POPPAGEB, PAGEOUT. It copies nothing for zero bytes or for a copy that would run past the page. */
extern uint8_t memory_page, memory_writes, memory_pages[MEMORY_TOTAL_REGIONS], overlay_current;
extern uint16_t memory_offset, memory_length;
extern void *memory_buffer;
void memory_copy(void);
uint8_t memory_reserve(void);

uint8_t memory_init(void)
{
    uint8_t i;
    for (i = 0; i < MEMORY_REGIONS; ++i) {
        if (memory_pages[i]) continue;      /* a reconnect keeps the pages it holds */
        /* Only the loader fills assets and overlays: a page reserved here would be blank. */
        if (i >= MEMORY_ASSETS) return 0;
        memory_pages[i] = memory_reserve();
        if (!memory_pages[i]) return 0;
    }
    return 1;
}
uint8_t memory_boot(void)
{
    if (!memory_init()) return 0;
    overlay_current = 0xFF;
    memory_write(MEMORY_COLD, 0, (const void *)MEMORY_COLD_LOAD, MEMORY_PAGE_BYTES);
    return 1;
}
/* Without the cold page a reference reads as empty; nothing else may map page 0. */
const char *memory_text(const char *text) __z88dk_fastcall
{
    uint16_t ref = (uint16_t)text;
    if (!ref || ref >= MESSAGE_REFERENCE_END) return text;
    if (memory_pages[MEMORY_COLD]) memory_read(MEMORY_COLD, (ref - 1) * MESSAGE_BYTES, line, MESSAGE_BYTES);
    return line;
}
void memory_unpack(uint16_t offset, void *target) __z88dk_callee
{
    if (!(memory_page = memory_pages[MEMORY_ASSETS])) return;
    memory_offset = offset; memory_buffer = target; memory_length = 1; memory_writes = 2;
    memory_copy();
}
#endif
