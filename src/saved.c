/* Spectranext XFS favourite and blocked lists. GPL-2.0-only. */
#include "saved.h"
#include "codec.h"
#include "spxf.h"
#include "spxn_rom.h"
#include <string.h>

#define LIST_BYTES SAVED_LIST_BYTES
OUIJA_STATIC_ASSERT(saved_list_layout, 4u + SAVED_LIMIT * 17u + 1u == SAVED_LIST_BYTES);
static const char *const list_files[] = {"/OUIJAZX.FAV", "/OUIJAZX.FTMP", "/OUIJAZX.BLK", "/OUIJAZX.BTMP"};
static const char list_magic[2][5] = {"OZF1", "OZB1"}; /* SDCC keeps one copy per literal use */
static char favorites[LIST_BYTES], blocked[LIST_BYTES];
static uint8_t lists_ready[2];

static uint8_t checksum(const char *bytes, uint8_t size) __z88dk_callee
{
    uint8_t result = 0;
    while (size--) result ^= *bytes++;
    return result;
}
#define LIST_SUM(list) checksum(list, (uint8_t)(LIST_BYTES - 1))

static uint8_t read_exact(uint8_t fd, char *out, uint8_t size) __z88dk_callee
{
    while (size) {
        int16_t n = spxf_read(fd, out, size);
        if (n <= 0 || n > size) return 0;
        out += n;
        size -= (uint8_t)n;
    }
    return 1;
}

/* OZF2/OZB2 have 32 packed serials. Compact occupied slots in order; an
   over-capacity list must keep the network and all writes to that list closed. */
static uint8_t read_packed(uint8_t fd, char *list) __z88dk_callee
{
    static const char empty[8], hex[] = "0123456789abcdef";
    char block[64], *id, *out = list + 4;
    uint8_t groups = 4, used = 0, j, byte, sum = checksum(list, 4);
    while (groups--) {
        if (!read_exact(fd, block, sizeof block)) return 0;
        sum ^= checksum(block, sizeof block);
        for (id = block; id < block + sizeof block; id += 8) {
            if (!memcmp(id, empty, 8)) continue;
            if (used++ == SAVED_LIMIT) return 0;
            for (j = 0; j < 8; j++) {
                byte = (uint8_t)id[j];
                *out++ = hex[byte >> 4];
                *out++ = hex[byte & 15];
            }
            ++out; /* The scratch was zeroed, including each terminator. */
        }
    }
    return read_exact(fd, block, 1) && (uint8_t)*block == sum;
}

static uint8_t read_list(uint8_t fd, uint8_t l, char *list) __z88dk_callee
{
    uint8_t i;
    char *entry;
    if (!read_exact(fd, list, 4) || memcmp(list, list_magic[l], 3)) return 0;
    if (list[3] == '2') return read_packed(fd, list);
    if (list[3] != '1' || !read_exact(fd, list + 4, (uint8_t)(LIST_BYTES - 4)) ||
        checksum(list, (uint8_t)LIST_BYTES)) return 0;
    for (i = 0, entry = list + 4; i < SAVED_LIMIT; i++, entry += 17)
        if (entry[16] || (entry[0] && !valid_serial(entry))) return 0;
    return 1;
}
/* List 0 = favourites, 1 = blocked devices: magic, eight NUL-terminated serials, XOR. */
#define LIST(l) ((l) ? blocked : favorites)
static void load_list(uint8_t l, char *list) __z88dk_callee
{
    char extra;
    int16_t fd;
    uint8_t ok;
    memset(list, 0, LIST_BYTES);
    /* Without slot 0 the file state is unknown: refuse writes that would replace it.
       Only ENOENT is an empty list; any other failed open or read keeps the file read-only. */
    ok = spxf_select_slot(0) == SPXN_OK;
    spxn_rom_error_clear();
    fd = ok ? spxf_open(list_files[l << 1], SPXF_RDONLY, 0) : -1;
    if (fd >= 0) {
        ok = read_list((uint8_t)fd, l, list) && spxf_read((uint8_t)fd, &extra, 1) == 0;
        spxf_close((uint8_t)fd);
    } else ok = ok && spxn_rom_error() == ROM_ERR_ENOENT;
    if (ok) {
        memcpy(list, list_magic[l], 4);
        list[LIST_BYTES - 1] = LIST_SUM(list);
        memcpy(LIST(l), list, LIST_BYTES);
    }
    lists_ready[l] = ok;
}
uint8_t saved_load_all(char *scratch) __z88dk_fastcall
{
    load_list(0, scratch);
    load_list(1, scratch);
    return lists_ready[0] && lists_ready[1];
}

static uint8_t list_has(uint8_t l, const char *id) __z88dk_callee
{
    uint8_t i; const char *entry = LIST(l) + 4;
    if (!lists_ready[l]) return 0;
    for (i = 0; i < SAVED_LIMIT; i++, entry += 17)
        if (!strcmp(entry, id)) return 1;
    return 0;
}
/* Write the list atomically; the caller restores RAM if this fails. */
static uint8_t list_save(uint8_t l) __z88dk_fastcall
{
    char *list = LIST(l);
    list[LIST_BYTES - 1] = LIST_SUM(list);
    return spxf_replace_atomic(list_files[l << 1], list_files[(l << 1) + 1], list, LIST_BYTES) == SPXN_OK;
}
static uint8_t list_change(uint8_t l, uint8_t at, const char *id) __z88dk_callee
{
    char old[17], *list = LIST(l), *entry = list + 4 + at * 17;
    memcpy(old, entry, 17);
    if (id) strcpy(entry, id); else memset(entry, 0, 17);
    if (list_save(l)) return 1;
    memcpy(entry, old, 17); list[LIST_BYTES - 1] = LIST_SUM(list);
    return 0;
}
uint8_t saved_ready(uint8_t l) __z88dk_fastcall { return l < 2 && lists_ready[l]; }
const char *saved_entry(uint8_t l, uint8_t index) __z88dk_callee
{
    const char *entry;
    if (!saved_ready(l) || index >= SAVED_LIMIT) return 0;
    entry = LIST(l) + 4 + index * 17;
    return *entry ? entry : 0;
}
uint8_t saved_remove(uint8_t l, uint8_t index) __z88dk_callee
{
    if (!saved_entry(l, index)) return 0;
    return list_change(l, index, 0);
}
static uint8_t list_set(uint8_t l, const char *id, uint8_t value) __z88dk_callee
{
    uint8_t i, at = SAVED_LIMIT; char *list = LIST(l), *entry;
    if (!lists_ready[l] || !id || !valid_serial(id)) return 0;
    for (i = 0; i < SAVED_LIMIT; i++) {
        entry = list + 4 + i * 17;
        if (!strcmp(entry, id)) { at = i; break; }
        if (!entry[0] && at == SAVED_LIMIT) at = i;
    }
    if (at == SAVED_LIMIT) return !value;
    return list_change(l, at, value ? id : 0);
}
uint8_t saved_is_favorite(const char *id) __z88dk_fastcall { return list_has(0, id); }
uint8_t saved_set_favorite(const char *id, uint8_t value) __z88dk_callee { return list_set(0, id, value); }
/* Blocking matches the serial MATCH reports; MATCH does not authenticate it. */
uint8_t saved_is_blocked(const char *id) __z88dk_fastcall { return list_has(1, id); }
uint8_t saved_set_blocked(const char *id, uint8_t value) __z88dk_callee { return list_set(1, id, value); }
