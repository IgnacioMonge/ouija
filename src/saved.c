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

static uint8_t list_checksum(const char *list) __z88dk_fastcall
{
    uint8_t result = 0, i;
    for (i = 0; i < 140; i++) result ^= list[i];
    return result;
}
/* List 0 = favourites, 1 = blocked devices: magic, eight NUL-terminated serials, XOR. */
#define LIST(l) ((l) ? blocked : favorites)
static void load_list(uint8_t l, char *list) __z88dk_callee
{
    char *entry, extra;
    int16_t fd, n; uint8_t i = 0, done = 0, ok;
    memset(list, 0, LIST_BYTES);
    /* Without slot 0 the file state is unknown: refuse writes that would replace it.
       Only ENOENT is an empty list; any other failed open or read keeps the file read-only. */
    ok = spxf_select_slot(0) == SPXN_OK;
    spxn_rom_error_clear();
    fd = ok ? spxf_open(list_files[l << 1], SPXF_RDONLY, 0) : -1;
    if (fd >= 0) {
        while (done < LIST_BYTES) {
            n = spxf_read((uint8_t)fd, list + done, LIST_BYTES - done);
            if (n <= 0 || n > (int16_t)(LIST_BYTES - done)) { ok = 0; break; }
            done += (uint8_t)n;
        }
        if (ok && spxf_read((uint8_t)fd, &extra, 1) != 0) ok = 0;
        spxf_close((uint8_t)fd);
        if (ok && !memcmp(list, list_magic[l], 4) && list_checksum(list) == (uint8_t)list[140])
            for (entry = list + 4; i < SAVED_LIMIT && !entry[16] && (!entry[0] || valid_serial(entry)); ++i)
                entry += 17;
        if (i < SAVED_LIMIT) ok = 0;
    } else if (ok && spxn_rom_error() == ROM_ERR_ENOENT) {
        memcpy(list, list_magic[l], 4); list[140] = list_checksum(list);
    } else ok = 0;
    if (ok) memcpy(LIST(l), list, LIST_BYTES);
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
    memcpy(list, list_magic[l], 4); list[140] = list_checksum(list);
    return spxf_replace_atomic(list_files[l << 1], list_files[(l << 1) + 1], list, LIST_BYTES) == SPXN_OK;
}
static uint8_t list_change(uint8_t l, uint8_t at, const char *id) __z88dk_callee
{
    char old[17], *list = LIST(l), *entry = list + 4 + at * 17;
    memcpy(old, entry, 17);
    if (id) strcpy(entry, id); else memset(entry, 0, 17);
    if (list_save(l)) return 1;
    memcpy(entry, old, 17); list[140] = list_checksum(list);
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
