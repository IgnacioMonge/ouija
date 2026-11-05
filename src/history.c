/* SpecTalkZX inbox pattern: fixed-row seek and complete XFS transfers.
   Slot 0 must be local XFS. Session file only; no explicit flash commit.
   GPL-2.0-only. */
#include "history.h"
#include "spxf.h"
#include <string.h>

static uint8_t active, handle;
static char read_row[64], write_row[64];

void history_close(void)
{
    if (active) (void)spxf_close(handle);
    active = 0;
}

static uint8_t seek_row(uint16_t key)
{
    uint32_t position;
    uint16_t offset;
    if (!active || key > 255u) return 0;
    offset = (uint16_t)(key << 6);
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
    uint16_t row;
    if (active) return 1;
    if (spxn_detect() != 1 || spxf_select_slot(0) != SPXN_OK) return 0;
    fd = spxf_open("/OUIJAZX.HST", SPXF_RDWR | SPXF_CREAT | SPXF_TRUNC, 0);
    if (fd < 0) return 0;
    handle = (uint8_t)fd;
    active = 1;
    memset(write_row, 0, sizeof write_row);
    /* Sparse writes beyond EOF have no physical proof; reserve all rows once. */
    for (row = 0; row < 256u; ++row) {
        if (!write_record()) { history_close(); return 0; }
    }
    return 1;
}

const char *history_read(uint16_t key) SPXN_FASTCALL
{
    uint8_t done = 0, i;
    int16_t n;
    if (!seek_row(key)) return 0;
    while (done < 64u) {
        n = spxf_read(handle, read_row + done, (uint16_t)(64u - done));
        if (n <= 0 || n > (int16_t)(64u - done)) return 0;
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
    if (!text) return 0;
    while (text[n]) {
        if (n == 63u || (uint8_t)text[n] < 32u || (uint8_t)text[n] > 126u) return 0;
        ++n;
    }
    if (!seek_row(key)) return 0;
    memset(write_row, 0, sizeof write_row);
    memcpy(write_row, text, n);
    return write_record();
}
