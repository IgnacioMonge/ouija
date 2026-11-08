/* SpecTalkZX inbox pattern: fixed-row seek and complete XFS transfers.
   Slot 0 must be local XFS. Session file only; no explicit flash commit.
   GPL-2.0-only. */
#include "history.h"
#include "spxf.h"
#include <string.h>

static uint8_t active, handle;
/* T-27: next is the record at the file position, NO_ROW when unknown. Each XFS call
   costs far more than its 64 bytes, and a chat page reads consecutive rows. */
#define NO_ROW 0xFFFFu
static uint16_t allocated, next;
static char read_row[64], write_row[64];

#ifdef OUIJA_HOST
void history_close(void)
{
    if (active) (void)spxf_close(handle);
    active = 0;
    allocated = 0;
}
#endif

static uint8_t seek_row(uint16_t key)
{
    uint32_t position;
    uint16_t offset;
    if (!active || key > 255u) return 0;
    offset = (uint16_t)(key << 6);
    next = NO_ROW; /* known again once a read completes */
    return spxf_seek(handle, (int32_t)offset, SPXF_SEEK_SET, &position) == SPXN_OK &&
           position == offset;
}

static uint8_t write_record(void)
{
    uint8_t done = 0;
    int16_t n;
    while (done < 64u) {
        n = spxf_write(handle, write_row + done, (uint16_t)(64u - done));
        if (n <= 0 || n > (int16_t)(64u - done)) return 0;
        done = (uint8_t)(done + n);
    }
    return 1;
}

uint8_t history_init(void)
{
    int16_t fd;
    if (active) return 1;
    if (spxn_detect() != 1 || spxf_select_slot(0) != SPXN_OK) return 0;
    fd = spxf_open("/OUIJAZX.HST", SPXF_RDWR | SPXF_CREAT | SPXF_TRUNC, 0);
    if (fd < 0) return 0;
    handle = (uint8_t)fd;
    active = 1;
    allocated = next = 0;
    return 1;
}

const char *history_read(uint16_t key) SPXN_FASTCALL
{
    uint8_t done = 0, i;
    int16_t n;
    if (!active || key > 255u) return 0;
    if (key >= allocated) {
        read_row[0] = 0;
        return read_row;
    }
    /* Consecutive rows continue from the last read without a seek. */
    if (key != next && !seek_row(key)) return 0;
    /* Not key + 1 alone: SDCC 4.5 cleared its high byte, so row 255 left next at 0. */
    next = key < 255u ? key + 1u : NO_ROW;
    while (done < 64u) {
        n = spxf_read(handle, read_row + done, (uint16_t)(64u - done));
        if (n <= 0 || n > (int16_t)(64u - done)) {
            next = NO_ROW;
            return 0;
        }
        done = (uint8_t)(done + n);
    }
    for (i = 0; i < 64u; ++i) {
        if (!read_row[i]) return read_row;
        if ((uint8_t)read_row[i] < 32u || (uint8_t)read_row[i] > 126u) return 0;
    }
    return 0;
}

uint8_t history_write(uint16_t key, const char *text) SPXN_CALLEE
{
    uint8_t n = 0;
    char first;
    if (!text) return 0;
    while (text[n]) {
        if (n == 63u || (uint8_t)text[n] < 32u || (uint8_t)text[n] > 126u) return 0;
        ++n;
    }
    if (!seek_row(allocated < key ? allocated : key)) return 0;
    memset(write_row, 0, sizeof write_row);
    while (allocated < key) {
        if (!write_record()) return 0;
        ++allocated;
    }
    memcpy(write_row, text, n);
    /* Byte 0 is committed last: an interrupted transfer reads as unavailable, never mixed. */
    first = write_row[0];
    write_row[0] = 1;
    if (!write_record()) return 0;
    if (key == allocated) ++allocated;
    if (!seek_row(key)) return 0;
    write_row[0] = first;
    return spxf_write(handle, write_row, 1) == 1;
}
