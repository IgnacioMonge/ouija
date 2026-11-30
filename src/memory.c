/* Memoria: SRAM regions behind two copies. Copyright (C) 2026 M. Ignacio Monge Garcia;
   GPL-2.0-only. */
#include "memory.h"
#include <string.h>

OUIJA_STATIC_ASSERT(directory_fits_page, MEMORY_DIRECTORY_BYTES <= MEMORY_PAGE_BYTES);
OUIJA_STATIC_ASSERT(drafts_fit_page, MEMORY_DRAFTS_BYTES <= MEMORY_PAGE_BYTES);
static const uint16_t region_bytes[MEMORY_REGIONS] = {MEMORY_DIRECTORY_BYTES, MEMORY_DRAFTS_BYTES};

#ifdef OUIJA_HOST
static uint8_t pages[MEMORY_REGIONS][MEMORY_PAGE_BYTES];
uint8_t memory_init(void) { return 1; }
static void copy(uint8_t region, uint16_t offset, void *to, const void *from, uint16_t length)
{
    if (to) memcpy(to, pages[region] + offset, length);
    else memcpy(pages[region] + offset, from, length);
}
#else
/* memory.asm: one DI window, PAGEIN, PUSHPAGEB page, LDIR, POPPAGEB, PAGEOUT. */
extern uint8_t memory_page;
extern uint16_t memory_source, memory_target, memory_length;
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
static void copy(uint8_t region, uint16_t offset, void *to, const void *from, uint16_t length)
{
    uint16_t window = MEMORY_WINDOW + offset;
    memory_page = pages[region];
    memory_source = to ? window : (uint16_t)from;
    memory_target = to ? (uint16_t)to : window;
    memory_length = length;
    memory_copy();
}
#endif

static uint8_t inside(uint8_t region, uint16_t offset, uint16_t length) __z88dk_callee
{
    return region < MEMORY_REGIONS && length && offset < region_bytes[region] &&
           length <= region_bytes[region] - offset;
}
void memory_read(uint8_t region, uint16_t offset, void *to, uint16_t length) __z88dk_callee
{
    if (inside(region, offset, length)) copy(region, offset, to, 0, length);
}
void memory_write(uint8_t region, uint16_t offset, const void *from, uint16_t length) __z88dk_callee
{
    if (inside(region, offset, length)) copy(region, offset, 0, from, length);
}
