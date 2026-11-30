/* Memoria: SRAM regions behind two copies. Copyright (C) 2026 M. Ignacio Monge Garcia;
   GPL-2.0-only. */
#include "memory.h"
#include <string.h>

OUIJA_STATIC_ASSERT(directory_fits_page, MEMORY_DIRECTORY_BYTES <= MEMORY_PAGE_BYTES);
OUIJA_STATIC_ASSERT(drafts_fit_page, MEMORY_DRAFTS_BYTES <= MEMORY_PAGE_BYTES);
OUIJA_STATIC_ASSERT(lists_fit_page, MEMORY_LISTS_BYTES <= MEMORY_PAGE_BYTES);
OUIJA_STATIC_ASSERT(catalog_fits_page, MEMORY_CATALOG_BYTES < MEMORY_PAGE_BYTES);
OUIJA_STATIC_ASSERT(references_small, MESSAGE_COUNT < MESSAGE_REFERENCE_END);
static char line[MESSAGE_BYTES];

#ifdef OUIJA_HOST
/* Host tests hold each region to its own size, so a stray record fails there. The cold page
   holds the catalogue from the start, as memory_boot leaves it on the cartridge. */
static const uint16_t region_bytes[MEMORY_REGIONS] = {MEMORY_DIRECTORY_BYTES, MEMORY_DRAFTS_BYTES, MEMORY_LISTS_BYTES,
                                                      MEMORY_CATALOG_BYTES};
static uint8_t pages[MEMORY_REGIONS][MEMORY_PAGE_BYTES];
#define MESSAGE_TEXT(name, text) text,
static const char *const catalog[] = {OUIJA_MESSAGES(MESSAGE_TEXT)};
uint8_t memory_init(void) { return 1; }
uint8_t memory_boot(void) { return 1; }
static uint8_t inside(uint8_t region, uint16_t offset, uint16_t length)
{
    return region < MEMORY_REGIONS && length && offset < region_bytes[region] &&
           length <= region_bytes[region] - offset;
}
void memory_read(uint8_t region, uint16_t offset, void *to, uint16_t length)
{
    if (inside(region, offset, length)) memcpy(to, pages[region] + offset, length);
}
void memory_write(uint8_t region, uint16_t offset, const void *from, uint16_t length)
{
    if (inside(region, offset, length)) memcpy(pages[region] + offset, from, length);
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
#else
/* memory.asm: one DI window, PAGEIN, PUSHPAGEB page, LDIR (or ZX0 when memory_writes is 2),
   POPPAGEB, PAGEOUT; it copies nothing for zero bytes or for a copy that would run past the page. */
extern uint8_t memory_page, memory_writes;
extern uint16_t memory_offset, memory_length;
extern void *memory_buffer;
void memory_copy(void);
uint8_t memory_reserve(void);
static uint8_t pages[MEMORY_REGIONS];

uint8_t memory_init(void)
{
    uint8_t i;
    for (i = 0; i < MEMORY_REGIONS; ++i) {
        if (pages[i]) continue;      /* a reconnect keeps the pages it holds */
        pages[i] = memory_reserve();
        if (!pages[i]) return 0;
    }
    return 1;
}
uint8_t memory_boot(void)
{
    if (!memory_init()) return 0;
    memory_write(MEMORY_COLD, 0, (const void *)MEMORY_COLD_LOAD, MEMORY_PAGE_BYTES);
    return 1;
}
static void copy(uint8_t region, uint16_t offset, void *buffer, uint16_t length, uint8_t writes)
{
    memory_page = pages[region]; memory_offset = offset; memory_buffer = buffer; memory_length = length;
    memory_writes = writes;
    memory_copy();
}
void memory_read(uint8_t region, uint16_t offset, void *to, uint16_t length) __z88dk_callee
{ copy(region, offset, to, length, 0); }
void memory_write(uint8_t region, uint16_t offset, const void *from, uint16_t length) __z88dk_callee
{ copy(region, offset, (void *)from, length, 1); }
/* Without the cold page a reference reads as empty; nothing else may map page 0. */
const char *memory_text(const char *text) __z88dk_fastcall
{
    uint16_t ref = (uint16_t)text;
    if (!ref || ref >= MESSAGE_REFERENCE_END) return text;
    if (pages[MEMORY_COLD]) copy(MEMORY_COLD, (ref - 1) * MESSAGE_BYTES, line, MESSAGE_BYTES, 0);
    return line;
}
void memory_unpack(uint16_t offset, void *target) __z88dk_callee
{ if (pages[MEMORY_COLD]) copy(MEMORY_COLD, offset, target, 1, 2); }
#endif
