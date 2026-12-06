/* Shared scripted XFS boundary for integrated and standalone preference tests. */
#include "spxf.h"
#include "spxn_rom.h"
#include "storage_scratch.h"
#include <assert.h>
#include <string.h>

static int atomic_failure;
static unsigned scratch_loans;
/* Persistencia's scratch: the history window, lent whole. */
uint8_t *storage_scratch(void) { static uint8_t window[STORAGE_SCRATCH_BYTES]; ++scratch_loans; return window; }
static char saved_favorites[SAVED_LIST_BYTES], saved_blocked[SAVED_LIST_BYTES], saved_cfg[8], *reading;
static int favorite_open, cfg_open, read_fault, close_failure;
static char *trailing_file; /* this file has one byte too many */
static unsigned favorite_size = SAVED_LIST_BYTES, blocked_size = SAVED_LIST_BYTES, cfg_size = 8;
static unsigned read_fragment = SAVED_LIST_BYTES, read_offset, read_calls, favorite_closes;
static int slot_failure;
/* As in the ROM bridge, the error byte only changes on a carry; open_errno 0 is a refusal before the ROM. */
static uint8_t rom_error, open_errno = ROM_ERR_ENOENT;
uint8_t spxn_rom_error(void) { return rom_error; }
void spxn_rom_error_clear(void) { rom_error = 0; }
int16_t spxf_select_slot(uint8_t slot) { assert(!slot); return slot_failure ? -1 : 0; }
int16_t spxf_open(const char *path, uint16_t flags, uint16_t mode)
{
    assert((!strcmp(path, "/OUIJAZX.FAV") || !strcmp(path, "/OUIJAZX.BLK") || !strcmp(path, "/OUIJAZX.CFG")) &&
           flags == SPXF_RDONLY && !mode);
    reading = !strcmp(path, "/OUIJAZX.CFG") ? saved_cfg : (path[9] == 'B' ? saved_blocked : saved_favorites);
    read_offset = read_calls = favorite_closes = 0;
    if (reading == saved_cfg ? cfg_open : favorite_open) return 4;
    if (open_errno) rom_error = open_errno;
    return -1;
}
int16_t spxf_read(uint8_t fd, void *data, uint16_t size)
{
    unsigned n, length = reading == saved_cfg ? cfg_size : (reading == saved_blocked ? blocked_size : favorite_size);
    assert(fd == 4 && (reading == saved_cfg ? cfg_open : favorite_open)); ++read_calls;
    if (read_fault && read_offset >= read_fragment) return (int16_t)read_fault;
    if (read_offset >= length) {
        if (read_offset == length && reading == trailing_file) {
            assert(size);
            *(char *)data = '!';
            ++read_offset;
            return 1;
        }
        return 0;
    }
    n = length - read_offset;
    if (n > read_fragment) n = read_fragment;
    if (n > size) n = size;
    memcpy(data, reading + read_offset, n); read_offset += n;
    return (int16_t)n;
}
int16_t spxf_close(uint8_t fd) { assert(fd == 4); ++favorite_closes; return close_failure ? -1 : 0; }
int16_t spxf_replace_atomic(const char *target, const char *temp, const void *data, uint16_t size)
{
    uint8_t is_cfg = !strcmp(target, "/OUIJAZX.CFG");
    uint8_t blocked_file = !strcmp(target, "/OUIJAZX.BLK");
    if (is_cfg) {
        assert(!strcmp(temp, "/OUIJAZX.CTMP") && size == sizeof saved_cfg);
        if (atomic_failure) return -1;
        memcpy(saved_cfg, data, size);
        cfg_size = size;
        cfg_open = 1;
        return 0;
    }
    assert(blocked_file ? !strcmp(temp, "/OUIJAZX.BTMP")
                        : !strcmp(target, "/OUIJAZX.FAV") && !strcmp(temp, "/OUIJAZX.FTMP"));
    assert(size == sizeof saved_favorites);
    /* 1: fails before RENAME; 2: RENAME published the file, then the call failed. */
    if (atomic_failure == 1) return -1;
    memcpy(blocked_file ? saved_blocked : saved_favorites, data, size);
    if (blocked_file) blocked_size = size; else favorite_size = size;
    /* A foreign valid file, with the intended slot but another entry changed. */
    if (atomic_failure == 3) {
        char *file = blocked_file ? saved_blocked : saved_favorites;
        file[4 + (SAVED_LIMIT - 1u) * 8u] ^= 1;
        file[SAVED_LIST_BYTES - 1] ^= 1;
    }
    return atomic_failure ? -1 : 0;
}
