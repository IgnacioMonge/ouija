/* Memoria for the contacts demo, which runs on a bare Spectrum without the cartridge: each
   region lives in ordinary RAM at its own size. Same contract as src/memory.c. GPL-2.0-only. */
#include "memory.h"
#include <string.h>

static uint8_t directory[MEMORY_DIRECTORY_BYTES], drafts[MEMORY_DRAFTS_BYTES], lists[MEMORY_LISTS_BYTES];
static uint8_t *const base[MEMORY_REGIONS] = {directory, drafts, lists};
static const uint16_t bytes[MEMORY_REGIONS] = {MEMORY_DIRECTORY_BYTES, MEMORY_DRAFTS_BYTES, MEMORY_LISTS_BYTES};

uint8_t memory_init(void) { return 1; }
static uint8_t *at(uint8_t region, uint16_t offset, uint16_t length)
{
    return length && offset < bytes[region] && length <= bytes[region] - offset ? base[region] + offset : 0;
}
void memory_read(uint8_t region, uint16_t offset, void *to, uint16_t length) __z88dk_callee
{
    uint8_t *p = at(region, offset, length);
    if (p) memcpy(to, p, length);
}
void memory_write(uint8_t region, uint16_t offset, const void *from, uint16_t length) __z88dk_callee
{
    uint8_t *p = at(region, offset, length);
    if (p) memcpy(p, from, length);
}
