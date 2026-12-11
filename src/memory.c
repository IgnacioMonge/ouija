/* Memoria: SRAM regions behind two copies. Copyright (C) 2026 M. Ignacio Monge Garcia;
   GPL-2.0-only. */
#include "memory.h"
#include <string.h>

OUIJA_STATIC_ASSERT(directory_lists_and_names_fit, MEMORY_FRIEND_NAMES_AT + MEMORY_FRIEND_NAMES_BYTES <= MEMORY_PAGE_BYTES);
OUIJA_STATIC_ASSERT(assets_and_drafts_fit_page, MEMORY_DRAFTS_AT + MEMORY_DRAFTS_BYTES <= MEMORY_PAGE_BYTES);
OUIJA_STATIC_ASSERT(saved_search_layout, MEMORY_LISTS == 0 && MEMORY_LISTS_AT == 2688u && SAVED_LIMIT == 32 && SAVED_LIST_BYTES == 261);
OUIJA_STATIC_ASSERT(catalog_fits_page, MEMORY_CATALOG_BYTES < MEMORY_PAGE_BYTES);
OUIJA_STATIC_ASSERT(overlay_and_length_fit_page, OVERLAY_SLOT_BYTES + 2u <= MEMORY_PAGE_BYTES);
OUIJA_STATIC_ASSERT(references_small, MESSAGE_COUNT < MESSAGE_REFERENCE_END);
OUIJA_STATIC_ASSERT(history_page_layout, HISTORY_ROWS * HISTORY_ROW_BYTES == MEMORY_PAGE_BYTES);
OUIJA_STATIC_ASSERT(history_record_layout, CHAT_WIDTH * 6u == (HISTORY_ROW_BYTES - 2u) * 8u);
/* memory.asm repeats these values by hand: change both together. */
OUIJA_STATIC_ASSERT(memory_asm_mirror, MEMORY_WINDOW == 0x2000u && MEMORY_PAGE_BYTES == 4096u && MEMORY_OWNER == 0x4Fu &&
                    MEMORY_REGIONS == 6 && MEMORY_TOTAL_REGIONS == 18 && MEMORY_HISTORY == 6 && HISTORY_KEYS == 1536 &&
                    HISTORY_ROW_BYTES == 32u && HISTORY_LINE_BYTES == 43u && OVERLAY_SLOT_BYTES == 3840u && OVL_MATCH_BSS_BYTES == 768u &&
                    MEMORY_ASSETS == 2 && MEMORY_OVL_FIRST == 3 && MEMORY_HISTORY_READ == 0 && MEMORY_HISTORY_WRITE == 1);
static char line[MESSAGE_BYTES];

#ifdef OUIJA_HOST
/* Host tests hold each page to the bytes its regions use, so a stray record fails there. The
   cold page holds the catalogue from the start, as memory_boot leaves it on the cartridge. */
static const uint16_t region_bytes[MEMORY_REGIONS] = {
    MEMORY_FRIEND_NAMES_AT + MEMORY_FRIEND_NAMES_BYTES, MEMORY_CATALOG_BYTES, MEMORY_DRAFTS_AT + MEMORY_DRAFTS_BYTES,
    MEMORY_PAGE_BYTES, MEMORY_PAGE_BYTES, MEMORY_PAGE_BYTES
};
static uint8_t pages[MEMORY_REGIONS][MEMORY_PAGE_BYTES];
/* The host keeps each history row as the string it reads back as; 0 in its first byte: never written. */
static char history_rows[HISTORY_KEYS][HISTORY_LINE_BYTES];
#define MESSAGE_TEXT(name, text) text,
static const char *const catalog[] = {OUIJA_MESSAGES(MESSAGE_TEXT)};
uint8_t memory_init(void) { return 1; }
uint8_t memory_boot(void) { return 1; }
static uint8_t inside(uint8_t region, uint16_t offset, uint16_t length)
{
    uint16_t bytes = region < MEMORY_REGIONS ? region_bytes[region] : 0;
    return length && offset < bytes && length <= bytes - offset;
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
        const uint8_t *p = pages[MEMORY_LISTS] + MEMORY_LISTS_AT + list * SAVED_LIST_BYTES + 4;
        for (i = 0; i < SAVED_LIMIT; ++i, p += 8)
            if (!memcmp(p, key, 8)) return i;
    }
    return SAVED_LIMIT;
}
uint8_t memory_list_matches(uint8_t list, const uint8_t *entries)
{
    return list < 2 && !memcmp(pages[MEMORY_LISTS] + MEMORY_LISTS_AT + list * SAVED_LIST_BYTES + 4, entries, SAVED_LIMIT * 8u);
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
uint8_t memory_history(uint16_t key, char *row, uint8_t mode)
{
    char *kept;
    uint8_t i;
    if (key >= HISTORY_KEYS) return 0;
    kept = history_rows[key];
    if (mode == MEMORY_HISTORY_READ) {
        if (!kept[0]) return 0;
        strcpy(row, kept);
        return 1;
    }
    strcpy(kept, row);
    for (i = 2; kept[i]; ++i)
        if (kept[i] >= 96) kept[i] -= 32;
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
    for (i = 0; i < MEMORY_TOTAL_REGIONS; ++i) {
        if (memory_pages[i]) continue;      /* a reconnect keeps the pages it holds */
        /* Only the loader fills assets and overlays: a page reserved here would be blank. */
        if (i >= MEMORY_ASSETS && i < MEMORY_HISTORY) return 0;
        memory_pages[i] = memory_reserve();
        if (!memory_pages[i]) return 0;
    }
    return 1;
}
uint8_t memory_boot(void)
{
    if (!memory_init()) return 0;
    overlay_current = 0xFF;
    memory_write(MEMORY_COLD, 0, (const void *)MEMORY_COLD_LOAD, MEMORY_CATALOG_BYTES);
    return 1;
}
/* Without the cold page a reference reads as empty; nothing else may map page 0. */
const char *memory_text(const char *text) __z88dk_fastcall
{
    uint16_t ref = (uint16_t)text;
    if (!ref || ref >= MESSAGE_REFERENCE_END) return text;
    if (ref > MESSAGE_COUNT) return "";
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
