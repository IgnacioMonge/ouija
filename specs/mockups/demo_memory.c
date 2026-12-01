/* Memoria for the contacts demo, which runs on a bare Spectrum without the cartridge: each
   region lives in ordinary RAM at its own size. Same contract as src/memory.c. GPL-2.0-only. */
#include "memory.h"
#include <string.h>

static uint8_t directory[MEMORY_DIRECTORY_BYTES], drafts[MEMORY_DRAFTS_BYTES], lists[MEMORY_LISTS_BYTES];
static uint8_t *const base[MEMORY_COLD] = {directory, drafts, lists};
static const uint16_t bytes[MEMORY_COLD] = {MEMORY_DIRECTORY_BYTES, MEMORY_DRAFTS_BYTES, MEMORY_LISTS_BYTES};
/* UI assets use the cartridge's logical offsets, without storing its unused catalogue gap. */
extern const uint8_t demo_cold[MEMORY_MENU_AT + MEMORY_MENU_BYTES - MEMORY_FRAME_AT];
void demo_unpack(const void *from, void *target) __z88dk_callee;
OUIJA_STATIC_ASSERT(demo_cold_slots, MEMORY_FRAME_SLOT == 640u && MEMORY_THEME_SLOT == 96u);

#define MESSAGE_TEXT(name, text) text,
static const char *const catalog[] = {OUIJA_MESSAGES(MESSAGE_TEXT)};
uint8_t memory_init(void) { return 1; }
uint8_t memory_boot(void) { return 1; }
/* The demo keeps its notices resident; demo_cold.asm keeps the UI assets. */
const char *memory_text(const char *text) __z88dk_fastcall
{
    uint16_t ref = (uint16_t)text;
    return !ref || ref >= MESSAGE_REFERENCE_END ? text : ref > MESSAGE_COUNT ? "" : catalog[ref - 1];
}
static uint8_t *at(uint8_t region, uint16_t offset, uint16_t length)
{
    return region < MEMORY_COLD && length && offset < bytes[region] && length <= bytes[region] - offset ? base[region] + offset : 0;
}
void memory_unpack(uint16_t offset, void *target) __z88dk_callee
{
    if (offset >= MEMORY_FRAME_AT && offset < MEMORY_MENU_AT)
        demo_unpack(demo_cold + (offset - MEMORY_FRAME_AT), target);
}
void memory_read(uint8_t region, uint16_t offset, void *to, uint16_t length) __z88dk_callee
{
    const uint8_t *p;
    if (region == MEMORY_COLD) {
        if (offset >= MEMORY_FRAME_AT && offset < MEMORY_MENU_AT + MEMORY_MENU_BYTES &&
            length <= MEMORY_MENU_AT + MEMORY_MENU_BYTES - offset)
            memcpy(to, demo_cold + (offset - MEMORY_FRAME_AT), length);
        return;
    }
    p = at(region, offset, length);
    if (p) memcpy(to, p, length);
}
void memory_write(uint8_t region, uint16_t offset, const void *from, uint16_t length) __z88dk_callee
{
    uint8_t *p = at(region, offset, length);
    if (p) memcpy(p, from, length);
}
