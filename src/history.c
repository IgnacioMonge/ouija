/* Persistencia: the chat history, one packed row per record in the chat's cartridge SRAM page
   (Memoria), and the scratch buffer the saved lists borrow. The history lasts until power-off:
   nothing writes it to XFS. GPL-2.0-only. */
#include "history.h"
#include "storage_scratch.h"
#include "memory.h"

#ifdef OUIJA_HOST
static char window[STORAGE_SCRATCH_BYTES], row[HISTORY_LINE_BYTES];
#else
/* Both below the origin, in RAM the BASIC loader has finished with: outside the TAP and the BSS.
   Neither is read before it is written. */
#define window ((char *)LOW_RAM_SCRATCH)
#define row ((char *)LOW_RAM_ROW)
#endif
OUIJA_STATIC_ASSERT(scratch_below_row, LOW_RAM_SCRATCH + STORAGE_SCRATCH_BYTES <= LOW_RAM_ROW);
OUIJA_STATIC_ASSERT(row_below_origin, LOW_RAM_ROW + HISTORY_LINE_BYTES <= LOW_RAM_END);
OUIJA_STATIC_ASSERT(xfs_verify_chunk, SAVED_LIST_BYTES == 261u);

uint8_t *storage_scratch(void) { return (uint8_t *)window; }

/* The XFS verifier reads into the second half while the first holds the candidate file. */
uint8_t *storage_verify_buffer(void) { return (uint8_t *)window + SAVED_LIST_BYTES; }

const char *history_read(uint16_t key) __z88dk_fastcall
{
    return memory_history(key, row, MEMORY_HISTORY_READ) ? row : 0;
}

/* Memoria stores the first character, drops the second and packs the rest: the row must be
   printable, with a space second and at most CHAT_WIDTH characters after it. */
uint8_t history_write(uint16_t key, const char *text) __z88dk_callee
{
    uint8_t n = 0;
    if (!text) return 0;
    for (; text[n]; ++n)
        if (n == HISTORY_LINE_BYTES - 1u || (uint8_t)text[n] < 32u || (uint8_t)text[n] > 126u) return 0;
    if (n < 2u || text[1] != ' ') return 0;
    return memory_history(key, (char *)text, MEMORY_HISTORY_WRITE);
}
