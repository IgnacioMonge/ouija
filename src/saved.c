/* Spectranext XFS favourite and blocked lists. GPL-2.0-only. */
#include "saved.h"
#include "codec.h"
#include "spxf.h"
#include "spxn_rom.h"
#include <string.h>

/* List 0 = favourites, 1 = blocked devices: magic, SAVED_LIMIT 8-byte serials (all zero when
   free), XOR of everything before it. Files of the first format (OZF1/OZB1: eight hex serials
   with their NULs, 141 bytes) are read once and saved in this one at the next change. */
#define LIST_BYTES SAVED_LIST_BYTES
#define SUM_AT (LIST_BYTES - 1u)
#define OLD_BYTES 141u
#define OLD_LIMIT 8u
static const char *const list_files[] = {"/OUIJAZX.FAV", "/OUIJAZX.FTMP", "/OUIJAZX.BLK", "/OUIJAZX.BTMP"};
static const char list_magic[2][5] = {"OZF2", "OZB2"}, old_magic[2][5] = {"OZF1", "OZB1"};
static uint8_t favorites[LIST_BYTES], blocked[LIST_BYTES];
static uint8_t lists_ready[2];
static char entry_text[17];
static const uint8_t no_serial[8];

#define LIST(l) ((l) ? blocked : favorites)
static uint8_t *entry_at(uint8_t l, uint8_t i) __z88dk_callee { return LIST(l) + 4 + i * 8u; }

static uint8_t checksum(const uint8_t *data, uint16_t size) __z88dk_callee
{
    uint8_t result = 0;
    while (size--) result ^= *data++;
    return result;
}

/* OZF1/OZB1 in place: each serial, upper or lower case, packed in its slot. */
static uint8_t migrate(uint8_t *list) __z88dk_fastcall
{
    uint8_t packed[OLD_LIMIT * 8], i, k;
    char *entry, text[17];
    if (checksum(list, OLD_BYTES - 1) != list[OLD_BYTES - 1]) return 0;
    memset(packed, 0, sizeof packed);
    for (i = 0, entry = (char *)list + 4; i < OLD_LIMIT; ++i, entry += 17) {
        if (entry[16]) return 0;
        if (!entry[0]) continue;
        for (k = 0; k < 17; ++k) text[k] = entry[k] >= 'A' && entry[k] <= 'F' ? entry[k] + 32 : entry[k];
        if (!serial_pack(text, packed + i * 8)) return 0;
    }
    memset(list + 4, 0, LIST_BYTES - 4);
    memcpy(list + 4, packed, sizeof packed);
    return 1;
}

static void load_list(uint8_t l) __z88dk_fastcall
{
    uint8_t *list = LIST(l);
    int16_t fd, n;
    uint16_t done = 0;
    uint8_t ok;
    memset(list, 0, LIST_BYTES);
    /* Without slot 0 the file state is unknown: refuse writes that would replace it.
       Only ENOENT is an empty list; any other failed open or read keeps the file read-only. */
    ok = spxf_select_slot(0) == SPXN_OK;
    spxn_rom_error_clear();
    fd = ok ? spxf_open(list_files[l << 1], SPXF_RDONLY, 0) : -1;
    if (fd >= 0) {
        while (done < LIST_BYTES) {
            n = spxf_read((uint8_t)fd, list + done, LIST_BYTES - done);
            if (n < 0 || n > (int16_t)(LIST_BYTES - done)) { ok = 0; break; }
            if (!n) break;
            done += (uint16_t)n;
        }
        spxf_close((uint8_t)fd);
        if (ok) {
            if (done == LIST_BYTES && !memcmp(list, list_magic[l], 4)) ok = checksum(list, SUM_AT) == list[SUM_AT];
            else ok = done == OLD_BYTES && !memcmp(list, old_magic[l], 4) && migrate(list);
        }
    } else if (!ok || spxn_rom_error() != ROM_ERR_ENOENT) ok = 0;
    if (!ok) memset(list, 0, LIST_BYTES);
    lists_ready[l] = ok;
}
uint8_t saved_load_all(void)
{
    load_list(0);
    load_list(1);
    return lists_ready[0] && lists_ready[1];
}

/* The entry holding key, or SAVED_LIMIT. */
static uint8_t find(uint8_t l, const uint8_t *key) __z88dk_callee
{
    uint8_t i;
    for (i = 0; i < SAVED_LIMIT; i++) if (!memcmp(entry_at(l, i), key, 8)) return i;
    return SAVED_LIMIT;
}
static uint8_t list_has(uint8_t l, const char *id) __z88dk_callee
{
    uint8_t key[8];
    return lists_ready[l] && serial_pack(id, key) && find(l, key) < SAVED_LIMIT;
}
/* Write the list atomically; the caller restores RAM if this fails. */
static uint8_t list_save(uint8_t l) __z88dk_fastcall
{
    uint8_t *list = LIST(l);
    memcpy(list, list_magic[l], 4); list[SUM_AT] = checksum(list, SUM_AT);
    return spxf_replace_atomic(list_files[l << 1], list_files[(l << 1) + 1], list, LIST_BYTES) == SPXN_OK;
}
static uint8_t list_change(uint8_t l, uint8_t at, const uint8_t *key) __z88dk_callee
{
    uint8_t old[8], *entry = entry_at(l, at);
    memcpy(old, entry, 8);
    memcpy(entry, key, 8);
    if (list_save(l)) return 1;
    memcpy(entry, old, 8);
    return 0;
}
uint8_t saved_ready(uint8_t l) __z88dk_fastcall { return l < 2 && lists_ready[l]; }
const char *saved_entry(uint8_t l, uint8_t index) __z88dk_callee
{
    const uint8_t *entry;
    if (!saved_ready(l) || index >= SAVED_LIMIT) return 0;
    entry = entry_at(l, index);
    if (!memcmp(entry, no_serial, 8)) return 0;
    serial_text(entry, entry_text);
    return entry_text;
}
uint8_t saved_remove(uint8_t l, uint8_t index) __z88dk_callee
{
    if (!saved_entry(l, index)) return 0;
    return list_change(l, index, no_serial);
}
static uint8_t list_set(uint8_t l, const char *id, uint8_t value) __z88dk_callee
{
    uint8_t at, key[8];
    if (!lists_ready[l] || !serial_pack(id, key) || !memcmp(key, no_serial, 8)) return 0;
    at = find(l, key);
    if (at < SAVED_LIMIT) return value ? 1 : list_change(l, at, no_serial);
    if (!value) return 1;
    at = find(l, no_serial);
    return at < SAVED_LIMIT && list_change(l, at, key);
}
uint8_t saved_is_favorite(const char *id) __z88dk_fastcall { return list_has(0, id); }
uint8_t saved_set_favorite(const char *id, uint8_t value) __z88dk_callee { return list_set(0, id, value); }
/* Blocking matches the serial MATCH reports; MATCH does not authenticate it. */
uint8_t saved_is_blocked(const char *id) __z88dk_fastcall { return list_has(1, id); }
uint8_t saved_set_blocked(const char *id, uint8_t value) __z88dk_callee { return list_set(1, id, value); }
