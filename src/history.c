/* SpecTalkZX inbox pattern: fixed-row seek and complete XFS transfers.
   Slot 0 must be local XFS. Session file only; no explicit flash commit.
   GPL-2.0-only. */
#include "history.h"
#include "storage_scratch.h"
#include "memory.h"
#include "spxf.h"
#include <string.h>

static uint8_t active, handle, expect_older;
/* T-27: next is the record at the file position, NO_ROW when unknown. Each XFS call
   costs far more than its 64 bytes, and a chat page reads consecutive rows.
   T-36: one read fills up to WINDOW rows from base, so a page of 12 costs a seek and two
   reads, not 12 calls. Any write drops the window before its I/O. */
#define NO_ROW 0xFFFFu
#define WINDOW STORAGE_SCRATCH_ROWS
#define LAST_KEY (HISTORY_KEYS - 1u)
/* Records are 64 bytes so that a key becomes its file offset with a shift. */
OUIJA_STATIC_ASSERT(record_is_64, HISTORY_ROW_BYTES == 64u);
static uint16_t allocated, next, base;
static uint8_t loaded; /* base + loaded <= allocated <= HISTORY_KEYS */
/* The XFS verifier reads into the second half while the first holds the candidate file.
   History and saves run synchronously. storage_scratch() invalidates the cached rows. */
static char window[2u * SAVED_LIST_BYTES];
OUIJA_STATIC_ASSERT(history_window_fits, STORAGE_SCRATCH_BYTES <= sizeof window);
OUIJA_STATIC_ASSERT(xfs_verify_chunk, SAVED_LIST_BYTES == 261u);

#ifdef OUIJA_HOST
void history_close(void)
{
    if (active) (void)spxf_close(handle);
    active = 0;
    allocated = 0;
    expect_older = 0;
}
#endif

static uint8_t seek_row(uint16_t key) SPXN_FASTCALL
{
    uint32_t position;
    uint16_t offset;
    if (!active || key > LAST_KEY) return 0;
    offset = (uint16_t)(key << 6);
    next = NO_ROW; /* known again once a read completes */
    return spxf_seek(handle, (int32_t)offset, SPXF_SEEK_SET, &position) == SPXN_OK &&
           position == offset;
}

static uint8_t write_record(const char *buf) SPXN_FASTCALL
{
    uint8_t done = 0;
    int16_t n;
    while (done < HISTORY_ROW_BYTES) {
        n = spxf_write(handle, buf + done, (uint16_t)(HISTORY_ROW_BYTES - done));
        if (n <= 0 || n > (int16_t)(HISTORY_ROW_BYTES - done)) return 0;
        done = (uint8_t)(done + n);
    }
    return 1;
}

uint8_t history_init(void)
{
    int16_t fd;
    uint16_t key;
    if (active) return 1;
    if (spxn_detect() != 1 || spxf_select_slot(0) != SPXN_OK) return 0;
    fd = spxf_open("/OUIJAZX.HST", SPXF_RDWR | SPXF_CREAT | SPXF_TRUNC, 0);
    if (fd < 0) return 0;
    handle = (uint8_t)fd;
    active = 1;
    allocated = next = 0;
    loaded = expect_older = 0;
    for (key = 0; key < HISTORY_KEYS; key += HISTORY_ROWS)
        (void)memory_history(key, 0, MEMORY_HISTORY_RESET);
    return 1;
}

void history_expect_older(void) { expect_older = 1; }

/* The saved lists borrow the window between reads; the next read loads it again. */
uint8_t *storage_scratch(void)
{
    loaded = 0;
    return (uint8_t *)window;
}

uint8_t *storage_verify_buffer(void)
{
    return (uint8_t *)window + SAVED_LIST_BYTES;
}

const char *history_read(uint16_t key) SPXN_FASTCALL
{
    uint16_t left, at;
    uint8_t i, rows, older = expect_older;
    int16_t n;
    char *row;
    expect_older = 0;
    if (!active || key > LAST_KEY) return 0;
    if (key >= allocated) return "";
    at = key - base; /* unsigned subtraction is past the window when key < base */
    if (at >= loaded) {
        loaded = 0;
        if (memory_history(key, window, MEMORY_HISTORY_READ) && window[0] != 1) {
            /* The mirror contains only validated or successfully committed rows. */
            return window;
        }
        /* An entering older row needs predecessors, bounded by its contact's ring. */
        at = older ? key & (HISTORY_ROWS - 1u) : 0;
        if (at >= WINDOW) at = WINDOW - 1u;
        /* Consecutive rows continue from the last read without a seek. */
        if (key - at != next && !seek_row(key - at)) return 0;
        base = key - at;
        rows = (uint16_t)(allocated - base) < WINDOW ? (uint8_t)(allocated - base) : WINDOW;
        loaded = 0;
        for (row = window, left = (uint16_t)rows << 6; left; row += n, left -= (uint16_t)n) {
            n = spxf_read(handle, row, left);
            if ((uint16_t)(n - 1) >= left) { /* none, an error or more than asked */
                next = NO_ROW;
                return 0;
            }
        }
        loaded = rows;
        /* HISTORY_KEYS after the final row matches no key. SDCC 4.5 once kept only the low byte of key + 1:
           tools/test_ui.py checks the sum on the Z80. */
        next = base + rows;
    }
    row = window + ((uint16_t)at << 6);
    for (i = 0; i < HISTORY_ROW_BYTES; ++i) {
        if (!row[i]) {
            (void)memory_history(key, row, MEMORY_HISTORY_WRITE);
            return row;
        }
        if ((uint8_t)row[i] < 32u || (uint8_t)row[i] > 126u) return 0;
    }
    return 0;
}

uint8_t history_write(uint16_t key, const char *text) SPXN_CALLEE
{
    char write_row[HISTORY_ROW_BYTES];
    uint8_t n = 0;
    char first;
    if (!text || key > LAST_KEY) return 0;
    loaded = 0; /* the bytes stay: text may point into the window */
    while (text[n]) {
        if (n == HISTORY_ROW_BYTES - 1u || (uint8_t)text[n] < 32u || (uint8_t)text[n] > 126u) return 0;
        ++n;
    }
    (void)memory_history(key, 0, MEMORY_HISTORY_INVALIDATE);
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
    if (spxf_write(handle, write_row, 1) != 1) return 0;
    (void)memory_history(key, write_row, MEMORY_HISTORY_WRITE);
    return 1;
}
