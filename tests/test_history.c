/* Bounded record storage over a scripted cartridge VFS, no product RAM mirror. */
#include "history.h"
#include "spxf.h"
#include "storage_scratch.h"
#include "memory.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* The file holds HISTORY_KEYS rows of 64 B. */
#define KEYS HISTORY_KEYS
#define LAST (KEYS - 1u)
#define MID (KEYS / 2u)

static unsigned char file[KEYS * 64u];
static unsigned position, length, reads, writes, seeks, opens, closes;
static unsigned limit = 512, calls_left; /* XFS transfers up to 32767 B per call */
static unsigned read_fail_at;
static int detect = 1, selected, is_open, bad_open, bad_seek, wrong_position;
static int bad_read, bad_write, zero_io, excess_io, count_down;
static unsigned char mirror[MAX_CHATS][MEMORY_PAGE_BYTES], mirrored[MAX_CHATS];
static unsigned optional_pages, reservations, full;

/* Script the optional SRAM boundary; zero optional pages exercises the original XFS path. */
uint8_t memory_history(uint16_t key, void *record, uint8_t mode)
{
    unsigned chat = key / HISTORY_ROWS, offset = (key % HISTORY_ROWS) * HISTORY_ROW_BYTES;
    assert(key < HISTORY_KEYS);
    if (mode == MEMORY_HISTORY_RESET) {
        memset(mirror[chat], 1, MEMORY_PAGE_BYTES);
        full = 0;
        return mirrored[chat];
    }
    if (!mirrored[chat] && mode == MEMORY_HISTORY_WRITE && !full) {
        ++reservations;
        if (optional_pages) {
            --optional_pages;
            mirrored[chat] = 1;
            memset(mirror[chat], 1, MEMORY_PAGE_BYTES);
        } else full = 1;
    }
    if (!mirrored[chat]) return 0;
    if (mode == MEMORY_HISTORY_READ) memcpy(record, mirror[chat] + offset, HISTORY_ROW_BYTES);
    else if (mode == MEMORY_HISTORY_WRITE) memcpy(mirror[chat] + offset, record, HISTORY_ROW_BYTES);
    else mirror[chat][offset] = 1;
    return 1;
}

int16_t spxn_detect(void) { return (int16_t)detect; }
int16_t spxf_select_slot(uint8_t slot)
{
    assert(!slot);
    return selected ? -1 : 0;
}
int16_t spxf_open(const char *path, uint16_t flags, uint16_t mode)
{
    ++opens;
    assert(!strcmp(path, "/OUIJAZX.HST") && !mode);
    assert(flags == (SPXF_RDWR | SPXF_CREAT | SPXF_TRUNC));
    if (bad_open) return -1;
    assert(!is_open);
    is_open = 1;
    position = length = 0;
    return 7;
}
int16_t spxf_close(uint8_t fd)
{
    assert(fd == 7 && is_open);
    is_open = 0;
    ++closes;
    return 0;
}
int16_t spxf_seek(uint8_t fd, int32_t offset, uint8_t whence, uint32_t *out)
{
    assert(fd == 7 && is_open && whence == SPXF_SEEK_SET);
    assert(offset >= 0 && offset <= (int32_t)(LAST * 64u) && !(offset & 63));
    ++seeks;
    if (bad_seek) return -1;
    position = (unsigned)offset;
    *out = (uint32_t)(position + wrong_position);
    return 0;
}
int16_t spxf_write(uint8_t fd, const void *data, uint16_t n)
{
    assert(fd == 7 && is_open && n && n <= 64);
    ++writes;
    if (bad_write || (count_down && !calls_left--)) return -1;
    if (zero_io) return 0;
    if (excess_io) return (int16_t)(n + 1);
    if (n > limit) n = (uint16_t)limit;
    assert(position + n <= sizeof file);
    memcpy(file + position, data, n);
    position += n;
    if (position > length) length = position;
    return (int16_t)n;
}
int16_t spxf_read(uint8_t fd, void *data, uint16_t n)
{
    assert(fd == 7 && is_open && n && n <= 6 * 64); /* one read fills the 6-row window */
    ++reads;
    if (bad_read || (read_fail_at && reads == read_fail_at)) return -1;
    if (zero_io) return 0;
    if (excess_io) return (int16_t)(n + 1);
    if (n > limit) n = (uint16_t)limit;
    if (n > length - position) n = (uint16_t)(length - position);
    memcpy(data, file + position, n);
    position += n;
    return (int16_t)n;
}

static const char *read_older(uint16_t key)
{
    history_expect_older();
    return history_read(key);
}

int main(void)
{
    unsigned i, old;
    const char *borrowed;
    char text[65];
    assert(!history_read(0) && !history_write(0, "closed"));
    detect = 0;
    assert(!history_init() && !opens);
    detect = 1; selected = 1;
    assert(!history_init() && !opens);
    selected = 0; bad_open = 1;
    assert(!history_init() && opens == 1 && !is_open);
    bad_open = 0;
    assert(history_init() && is_open && !writes && !length);
    assert(!history_write(KEYS, "invalid") && !history_write(65535, "invalid"));
    assert(!writes && !length && !seeks);
    assert(!strcmp(history_read(LAST), "") && !reads && !seeks);
    count_down = 1; calls_left = 2;
    assert(!history_write(LAST, "final slot") && length == 128);
    old = writes;
    assert(!history_write(KEYS, "invalid") && !history_write(65535, "invalid"));
    assert(writes == old && length == 128);
    count_down = 0;
    assert(history_write(LAST, "final slot") && length == KEYS * 64u);
    for (i = 0; i < LAST * 64; ++i) assert(!file[i]);
    assert(!strcmp(history_read(LAST), "final slot"));
    assert(history_write(0, "first slot"));
    old = opens;
    assert(history_init() && opens == old);
    assert(!strcmp(history_read(0), "first slot"));
    assert(!strcmp(history_read(LAST), "final slot"));
    assert(history_write(MID - 1, "low boundary") && history_write(MID, "high boundary"));
    assert(!strcmp(history_read(MID - 1), "low boundary"));
    assert(!strcmp(history_read(MID), "high boundary"));
    assert(!strcmp(history_read(0), "first slot"));
    assert(!strcmp(history_read(MID), "high boundary"));
    {
        unsigned old_reads = reads, old_seeks = seeks;
        old = writes;
        assert(!history_write(KEYS, "invalid") && !history_write(65535, "invalid"));
        assert(!strcmp(history_read(MID), "high boundary"));
        assert(reads == old_reads && seeks == old_seeks && writes == old && length == KEYS * 64u);
    }
    assert(history_write(31, "boundary one") && history_write(32, "boundary two"));
    assert(history_write(34, history_read(31) + 3));
    assert(!strcmp(history_read(34), "ndary one"));
    assert(!strcmp(history_read(31), "boundary one"));
    assert(!strcmp(history_read(32), "boundary two"));
    /* A chat page: one seek, then each read fills six rows and the next continues. */
    reads = seeks = 0;
    for (i = 48; i < 60; ++i) assert(history_read(i));
    assert(seeks == 1 && reads == 2);
    assert(history_read(58) && seeks == 1 && reads == 2); /* still in the window */
    assert(!strcmp(history_read(32), "boundary two") && seeks == 2 && reads == 3);
    /* A page across a 64-row ring's end: two windows. */
    reads = seeks = 0;
    for (i = 58; i < 64; ++i) assert(history_read(i));
    for (i = 0; i < 6; ++i) assert(history_read(i));
    assert(seeks == 2 && reads == 2);
    assert(history_write(33, "page edit") && !strcmp(history_read(33), "page edit"));
    /* A saved-list read borrows the same bytes and invalidates the history cache. */
    memset(storage_scratch(), 0xff, STORAGE_SCRATCH_BYTES);
    old = reads;
    assert(!strcmp(history_read(33), "page edit") && reads == old + 1);
    /* A write invalidates the window: the very first older step prefetches predecessors. */
    assert(history_write(33, "page edit"));
    reads = seeks = 0;
    assert(read_older(59) && reads == 1 && seeks == 1);
    for (i = 58; i >= 54; --i) assert(read_older((uint16_t)i));
    assert(reads == 1 && seeks == 1);
    for (i = 53; i >= 48; --i) assert(read_older((uint16_t)i));
    assert(reads == 2 && seeks == 2);
    /* Descending intent does not leak from hits into the next forward page/contact. */
    assert(history_write(33, "page edit"));
    assert(read_older(127) && read_older(126));
    reads = seeks = 0;
    for (i = 48; i < 60; ++i) assert(history_read((uint16_t)i));
    assert(reads == 2 && seeks == 1);
    /* The backward refill never reaches into the preceding contact's ring. */
    assert(history_write(33, "page edit"));
    reads = seeks = 0;
    assert(read_older(HISTORY_ROWS));
    assert(position == (HISTORY_ROWS + 6u) * 64u);
    for (i = 63; i >= 58; --i) assert(read_older((uint16_t)i));
    assert(reads == 2 && seeks == 2);
    assert(history_write(33, "page edit"));
    reads = seeks = 0;
    for (i = MID + 4; i >= MID - 6; --i) {
        const char *line = read_older((uint16_t)i);
        assert(line);
        if (i == MID) assert(!strcmp(line, "high boundary"));
        if (i == MID - 1) assert(!strcmp(line, "low boundary"));
    }
    assert(reads == 2 && seeks == 2);
    assert(!strcmp(read_older(LAST), "final slot"));
    assert(!strcmp(read_older(0), "first slot"));
    /* An invalid read consumes the hint too, leaving ascending pages unchanged. */
    assert(!read_older(KEYS));
    reads = seeks = 0;
    for (i = 48; i < 60; ++i) assert(history_read((uint16_t)i));
    assert(reads == 2 && seeks == 1);
    /* Nothing follows the last row: the next read seeks, whichever it is. */
    assert(history_read(LAST)); old = seeks;
    assert(!strcmp(history_read(0), "first slot") && seeks == old + 1);

    limit = 3;
    assert(history_write(77, "short I/O completes the entire row"));
    assert(!strcmp(history_read(77), "short I/O completes the entire row"));
    borrowed = history_read(77);
    assert(history_write(78, borrowed));
    assert(!strcmp(history_read(78), "short I/O completes the entire row"));
    assert(history_write(78, "x"));
    for (i = 78 * 64 + 1; i < 79 * 64; ++i) assert(!file[i]);
    memset(text, 'a', 63); text[63] = 0;
    assert(history_write(100, text) && !strcmp(history_read(100), text));
    /* A replacement interrupted mid-row, or before its commit byte, never mixes texts. */
    limit = 4; count_down = 1; calls_left = 2;
    assert(!history_write(100, "NEW message") && !history_read(100));
    calls_left = 16;
    assert(!history_write(100, "NEW message") && !history_read(100));
    count_down = 0;
    assert(history_write(100, "NEW message") && !strcmp(history_read(100), "NEW message"));
    assert(history_write(100, text) && !strcmp(history_read(100), text));
    limit = 512;
    text[63] = 'a'; text[64] = 0;
    old = writes;
    assert(!history_write(100, text) && writes == old);
    assert(!history_write(100, "unsafe\nrow") && !history_write(100, "unsafe\x7f"));
    assert(!history_write(100, "unsafe\xc3\xa9") && !history_write(100, 0));
    old = seeks;
    assert(!history_read(KEYS) && !history_write(65535, "bad key") && seeks == old);
    bad_seek = 1;
    assert(!history_read(0) && !history_write(0, "bad seek"));
    bad_seek = 0; wrong_position = 1;
    assert(!history_read(0) && !history_write(0, "bad position"));
    wrong_position = 0; bad_read = 1;
    assert(!history_read(0));
    bad_read = 0; bad_write = 1;
    assert(!history_write(0, "bad write"));
    bad_write = 0; zero_io = 1;
    assert(!history_read(0) && !history_write(0, "no progress"));
    zero_io = 0; excess_io = 1;
    assert(!history_read(0) && !history_write(0, "oversized count"));
    excess_io = 0;
    /* Partial backward refills complete all six rows; an I/O failure leaves no cache hit. */
    limit = 3;
    reads = seeks = 0;
    assert(read_older(59));
    assert(reads == 128 && seeks == 1);
    assert(read_older(58) && reads == 128 && seeks == 1);
    read_fail_at = reads + 2;
    assert(!read_older(47));
    read_fail_at = 0; limit = 512;
    reads = seeks = 0;
    for (i = 48; i < 60; ++i) assert(history_read((uint16_t)i));
    assert(reads == 2 && seeks == 1);
    memset(file + 100 * 64, 'a', 64);
    assert(!history_read(100));
    file[100 * 64 + 10] = 1;
    file[100 * 64 + 63] = 0;
    assert(!strcmp(history_read(0), "first slot")); /* the window leaves row 100 */
    assert(!history_read(100));
    history_close();
    old = closes;
    history_close();
    assert(closes == old && !history_read(0) && !history_write(0, "closed"));
    limit = 1;
    assert(history_init() && !strcmp(history_read(LAST), ""));
    assert(history_write(0, "first") && history_write(1, "borrowed"));
    {
        const char *borrowed;
        assert(!strcmp(history_read(0), "first"));
        borrowed = history_read(1);
        assert(history_write(5, borrowed) && history_write(0, "replacement"));
        assert(!strcmp(borrowed, "borrowed")); /* valid until the next history_read */
    }
    assert(!strcmp(history_read(5), "borrowed") && !*history_read(4));
    history_close();
    /* A/B restoration, all sixteen keys, background delivery markers and recycled rings. */
    memset(mirrored, 0, sizeof mirrored); full = 0; optional_pages = MAX_CHATS;
    limit = 512;
    assert(history_init());
    for (i = 0; i < MAX_CHATS; ++i)
        assert(history_write((uint16_t)(i * HISTORY_ROWS), "? background"));
    reads = seeks = 0;
    memset(storage_scratch(), 0xff, STORAGE_SCRATCH_BYTES);
    for (i = MAX_CHATS; i--;) assert(!strcmp(history_read((uint16_t)(i * HISTORY_ROWS)), "? background"));
    assert(!reads && !seeks);
    assert(history_write(HISTORY_ROWS, "+ background ACK"));
    assert(history_write(0, "! background failed"));
    memset(storage_scratch(), 0xff, STORAGE_SCRATCH_BYTES);
    reads = seeks = 0;
    assert(!strcmp(history_read(HISTORY_ROWS), "+ background ACK"));
    assert(!strcmp(history_read(0), "! background failed"));
    assert(!reads && !seeks);
    limit = 3;
    assert(history_write(2 * HISTORY_ROWS + 1, "short transfers stay coherent"));
    reads = seeks = 0;
    assert(!strcmp(history_read(2 * HISTORY_ROWS + 1), "short transfers stay coherent"));
    assert(!reads && !seeks);
    limit = 512;
    /* A recycled chat starts at row zero; the replacement never resurrects its old text. */
    assert(history_write(HISTORY_ROWS, "> replacement peer"));
    assert(!strcmp(history_read(HISTORY_ROWS), "> replacement peer"));
    memset(text, 'z', 63); text[63] = 0;
    assert(history_write(HISTORY_ROWS + 63, text));
    assert(!strcmp(history_read(HISTORY_ROWS + 63), text));
    assert(!history_write(HISTORY_ROWS + 63, "unsafe\nrow"));
    assert(!strcmp(history_read(HISTORY_ROWS + 63), text));
    /* Invalidate before mutation: failed transfer and failed commit cannot hit old SRAM. */
    limit = 4; count_down = 1; calls_left = 2;
    assert(!history_write(HISTORY_ROWS, "interrupted replacement"));
    assert(!history_read(HISTORY_ROWS));
    calls_left = 16;
    assert(!history_write(HISTORY_ROWS, "commit interrupted"));
    assert(!history_read(HISTORY_ROWS));
    count_down = 0; limit = 512;
    assert(history_write(HISTORY_ROWS, "coherent again"));
    assert(!strcmp(history_read(HISTORY_ROWS), "coherent again"));
    /* Reconnect keeps both session file and pages; a fresh truncated session drops mirrors. */
    old = opens;
    assert(history_init() && opens == old);
    assert(!strcmp(history_read(HISTORY_ROWS), "coherent again"));
    history_close();
    assert(history_init());
    assert(history_write(HISTORY_ROWS + 1, "new session"));
    assert(!strcmp(history_read(HISTORY_ROWS), ""));
    assert(!strcmp(history_read(HISTORY_ROWS + 1), "new session"));
    history_close();
    /* Four required pages plus just one optional: the remaining chats use XFS. */
    memset(mirrored, 0, sizeof mirrored); full = 0; optional_pages = 1; reservations = 0;
    assert(history_init());
    assert(history_write(0, "cached") && history_write(HISTORY_ROWS, "fallback"));
    assert(history_write(2 * HISTORY_ROWS, "second fallback") && reservations == 2);
    reads = seeks = 0;
    assert(!strcmp(history_read(0), "cached") && !reads && !seeks);
    assert(!strcmp(history_read(HISTORY_ROWS), "fallback") && reads == 1);
    assert(!strcmp(history_read(2 * HISTORY_ROWS), "second fallback") && reads == 2);
    assert(!strcmp(history_read(0), "cached") && reads == 2 && reservations == 2);
    history_close();
    puts("History cartridge VFS PASS");
    return 0;
}
