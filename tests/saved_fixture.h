/* Shared scripted XFS boundary for integrated and standalone preference tests. */
#include "spxf.h"
#include "spxn_rom.h"
#include <assert.h>
#include <string.h>

static int atomic_failure;
static char saved_favorites[261], saved_blocked[261], *reading, *trailing_file;
static int favorite_open, read_fault;
static unsigned favorite_size = 141, blocked_size = 141, read_fragment = 141, read_offset, read_calls, favorite_closes;
static int slot_failure;
/* As in the ROM bridge, the error byte only changes on a carry; open_errno 0 is a refusal before the ROM. */
static uint8_t rom_error, open_errno = ROM_ERR_ENOENT;
uint8_t spxn_rom_error(void) { return rom_error; }
void spxn_rom_error_clear(void) { rom_error = 0; }
int16_t spxf_select_slot(uint8_t slot) { assert(!slot); return slot_failure ? -1 : 0; }
int16_t spxf_open(const char *path, uint16_t flags, uint16_t mode)
{
    assert((!strcmp(path, "/OUIJAZX.FAV") || !strcmp(path, "/OUIJAZX.BLK")) && flags == SPXF_RDONLY && !mode);
    reading = path[9] == 'B' ? saved_blocked : saved_favorites;
    read_offset = read_calls = favorite_closes = 0;
    if (favorite_open) return 4;
    if (open_errno) rom_error = open_errno;
    return -1;
}
int16_t spxf_read(uint8_t fd, void *data, uint16_t size)
{
    unsigned n, length = reading == saved_blocked ? blocked_size : favorite_size;
    assert(fd == 4 && favorite_open); ++read_calls;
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
int16_t spxf_close(uint8_t fd) { assert(fd == 4); ++favorite_closes; return 0; }
int16_t spxf_replace_atomic(const char *target, const char *temp, const void *data, uint16_t size)
{
    uint8_t blocked_file = !strcmp(target, "/OUIJAZX.BLK");
    assert(blocked_file ? !strcmp(temp, "/OUIJAZX.BTMP")
                        : !strcmp(target, "/OUIJAZX.FAV") && !strcmp(temp, "/OUIJAZX.FTMP"));
    assert(size == 141);
    if (atomic_failure) return -1;
    if (blocked_file) blocked_size = size; else favorite_size = size;
    memcpy(blocked_file ? saved_blocked : saved_favorites, data, size); return 0;
}
