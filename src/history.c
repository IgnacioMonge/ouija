/* SpecTalkZX inbox pattern: fixed-row seek and complete XFS transfers.
   Slot 0 must be local XFS. Session file only; no explicit flash commit.
   GPL-2.0-only. */
#include "history.h"
#include "spxf.h"
#include <string.h>

static uint8_t active, handle;
/* T-27: next is the record at the file position, NO_ROW when unknown. Each XFS call
   costs far more than its 64 bytes, and a chat page reads consecutive rows.
   T-36: one read fills up to WINDOW rows from base, so a page of 12 costs a seek and two
   reads, not 12 calls. Any write drops the window before its I/O. */
#define NO_ROW 0xFFFFu
#define WINDOW 6u
static uint16_t allocated, next, base;
static uint8_t loaded; /* base + loaded <= allocated <= 512 */
static char window[WINDOW * 64u];

#ifdef OUIJA_HOST
void history_close(void)
{
    if (active) (void)spxf_close(handle);
    active = 0;
    allocated = 0;
}
#endif

static uint8_t seek_row(uint16_t key) SPXN_FASTCALL
{
    uint32_t position;
    uint16_t offset;
    if (!active || key > 511u) return 0;
    offset = (uint16_t)(key << 6);
    next = NO_ROW; /* known again once a read completes */
    return spxf_seek(handle, (int32_t)offset, SPXF_SEEK_SET, &position) == SPXN_OK &&
           position == offset;
}

static uint8_t write_record(const char *buf) SPXN_FASTCALL
{
    uint8_t done = 0;
    int16_t n;
    while (done < 64u) {
        n = spxf_write(handle, buf + done, (uint16_t)(64u - done));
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
    loaded = 0;
    return 1;
}

const char *history_read(uint16_t key) SPXN_FASTCALL
{
    uint16_t left, at;
    uint8_t i, rows;
    int16_t n;
    char *row;
    if (!active || key > 511u) return 0;
    if (key >= allocated) return "";
    at = key - base; /* unsigned subtraction is past the window when key < base */
    if (at >= loaded) {
        /* Consecutive rows continue from the last read without a seek. */
        if (key != next && !seek_row(key)) return 0;
        rows = (uint16_t)(allocated - key) < WINDOW ? (uint8_t)(allocated - key) : WINDOW;
        loaded = at = 0;
        base = key;
        for (row = window, left = (uint16_t)rows << 6; left; row += n, left -= (uint16_t)n) {
            n = spxf_read(handle, row, left);
            if ((uint16_t)(n - 1) >= left) { /* none, an error or more than asked */
                next = NO_ROW;
                return 0;
            }
        }
        loaded = rows;
        /* 512 after row 511 matches no key. SDCC 4.5 once kept only the low byte of key + 1:
           tools/test_ui.py checks the sum on the Z80. */
        next = key + rows;
    }
    row = window + ((uint16_t)at << 6);
    for (i = 0; i < 64u; ++i) {
        if (!row[i]) return row;
        if ((uint8_t)row[i] < 32u || (uint8_t)row[i] > 126u) return 0;
    }
    return 0;
}

uint8_t history_write(uint16_t key, const char *text) SPXN_CALLEE
{
    char write_row[64];
    uint8_t n = 0;
    char first;
    if (!text || key > 511u) return 0;
    loaded = 0; /* the bytes stay: text may point into the window */
    while (text[n]) {
        if (n == 63u || (uint8_t)text[n] < 32u || (uint8_t)text[n] > 126u) return 0;
        ++n;
    }
    if (!seek_row(allocated < key ? allocated : key)) return 0;
    memset(write_row, 0, sizeof write_row);
    while (allocated < key) {
        if (!write_record(write_row)) return 0;
        ++allocated;
    }
    memcpy(write_row, text, n);
    /* Byte 0 is committed last: an interrupted transfer reads as unavailable, never mixed. */
    first = write_row[0];
    write_row[0] = 1;
    if (!write_record(write_row)) return 0;
    if (key == allocated) ++allocated;
    if (!seek_row(key)) return 0;
    write_row[0] = first;
    return spxf_write(handle, write_row, 1) == 1;
}
