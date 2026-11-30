/* Memoria: SRAM regions behind two copies. Copyright (C) 2026 M. Ignacio Monge Garcia;
   GPL-2.0-only. */
#include "memory.h"
#include <string.h>

OUIJA_STATIC_ASSERT(directory_fits_page, MEMORY_DIRECTORY_BYTES <= MEMORY_PAGE_BYTES);
OUIJA_STATIC_ASSERT(drafts_fit_page, MEMORY_DRAFTS_BYTES <= MEMORY_PAGE_BYTES);
OUIJA_STATIC_ASSERT(lists_fit_page, MEMORY_LISTS_BYTES <= MEMORY_PAGE_BYTES);

#ifdef OUIJA_HOST
/* Host tests hold each region to its own size, so a stray record fails there. */
static const uint16_t region_bytes[MEMORY_REGIONS] = {MEMORY_DIRECTORY_BYTES, MEMORY_DRAFTS_BYTES, MEMORY_LISTS_BYTES};
static uint8_t pages[MEMORY_REGIONS][MEMORY_PAGE_BYTES];
uint8_t memory_init(void) { return 1; }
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
#else
/* memory.asm: one DI window, PAGEIN, PUSHPAGEB page, LDIR, POPPAGEB, PAGEOUT; it copies
   nothing for zero bytes or for a copy that would run past the page. */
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
void memory_read(uint8_t region, uint16_t offset, void *to, uint16_t length) __z88dk_callee
{
    memory_page = pages[region]; memory_offset = offset; memory_buffer = to; memory_length = length;
    memory_writes = 0;
    memory_copy();
}
void memory_write(uint8_t region, uint16_t offset, const void *from, uint16_t length) __z88dk_callee
{
    memory_page = pages[region]; memory_offset = offset; memory_buffer = (void *)from; memory_length = length;
    memory_writes = 1;
    memory_copy();
}
#endif
