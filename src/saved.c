/* Spectranext XFS favourite and blocked lists. GPL-2.0-only. */
#include "saved.h"
#include "codec.h"
#include "spxf.h"
#include "spxn_rom.h"
#include "memory.h"
#include "storage_scratch.h"
#include <string.h>

/* List 0 = favourites, 1 = blocked devices: magic, SAVED_LIMIT 8-byte serials (all zero when
   free), XOR of everything before it. Files of the first format (OZF1/OZB1: eight hex serials
   with their NULs, 141 bytes) are read once and saved in this one at the next change.
   Each list lives in the lists region (Memoria) exactly as its file holds it; an edit works on
   Persistencia's scratch and reaches SRAM only once the file has it. */
#define LIST_BYTES SAVED_LIST_BYTES
#define SUM_AT (LIST_BYTES - 1u)
#define OLD_BYTES 141u
#define OLD_LIMIT 8u
static const char *const list_files[] = {"/OUIJAZX.FAV", "/OUIJAZX.FTMP", "/OUIJAZX.BLK", "/OUIJAZX.BTMP"};
static const char list_magic[2][4] = {{'O','Z','F','2'}, {'O','Z','B','2'}};
static const char old_magic[2][4] = {{'O','Z','F','1'}, {'O','Z','B','1'}};
OUIJA_STATIC_ASSERT(list_fits_scratch, LIST_BYTES <= STORAGE_SCRATCH_BYTES);
OUIJA_STATIC_ASSERT(saved_search_slots, SAVED_LIMIT == 32u);
static uint8_t lists_ready[2];
static char entry_text[17];
static const uint8_t no_serial[8];

#define LIST_AT(l) ((l) ? LIST_BYTES : 0u)
#define ENTRY_AT(l, i) (LIST_AT(l) + 4u + (i) * 8u)
/* The list in the scratch, borrowed until the next history read or list call. */
static uint8_t *list_load(uint8_t l) __z88dk_fastcall
{
    uint8_t *list = storage_scratch();
    memory_read(MEMORY_LISTS, LIST_AT(l), list, LIST_BYTES);
    return list;
}

#ifdef OUIJA_HOST
static uint8_t checksum(const uint8_t *data, uint16_t size) __z88dk_callee
{
    uint8_t result = 0;
    while (size--) result ^= *data++;
    return result;
}

#else
static uint8_t checksum(const uint8_t *data, uint16_t size) __naked __z88dk_callee
{
    (void)data; (void)size;
    __asm
        pop de
        pop hl
        pop bc
        push de
        ld d, 0
    sum_loop:
        ld a, b
        or c
        jr z, sum_end
        ld a, (hl)
        xor d
        ld d, a
        inc hl
        dec bc
        jr sum_loop
    sum_end:
        ld l, d
        ret
    __endasm;
}
#endif

/* OZF1/OZB1 in place: each serial, upper or lower case, packed in its slot. */
static uint8_t migrate(uint8_t *list) __z88dk_fastcall
{
    uint8_t i, k, *out = list + 4;
    char *entry = (char *)out;
    if (checksum(list, OLD_BYTES)) return 0;
    /* Each 8-byte destination is at or behind its 17-byte source. */
    for (i = 0; i < OLD_LIMIT; ++i, entry += 17, out += 8) {
        if (entry[16]) return 0;
        if (entry[0]) {
            for (k = 0; k < 16; ++k)
                if (entry[k] >= 'A' && entry[k] <= 'F') entry[k] += 32;
            if (!serial_pack(entry, out)) return 0;
        } else memset(out, 0, 8);
    }
    memset(out, 0, LIST_BYTES - 4u - OLD_LIMIT * 8u);
    return 1;
}

/* The file into the scratch, checked: 1 when it holds a valid list (or none exists). */
static uint8_t read_list(uint8_t l) __z88dk_fastcall
{
    uint8_t *list = storage_scratch();
    int16_t fd, n;
    uint16_t done = 0;
    uint8_t ok;
    char extra; /* a longer file is not a list */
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
        if (ok && spxf_read((uint8_t)fd, &extra, 1) != 0) ok = 0;
        if (spxf_close((uint8_t)fd) != SPXN_OK) ok = 0;
        if (ok) {
            if (done == LIST_BYTES && !memcmp(list, list_magic[l], 4)) ok = checksum(list, SUM_AT) == list[SUM_AT];
            else ok = done == OLD_BYTES && !memcmp(list, old_magic[l], 4) && migrate(list);
        }
    } else if (!ok || spxn_rom_error() != ROM_ERR_ENOENT) ok = 0;
    return ok;
}
static void load_list(uint8_t l) __z88dk_fastcall
{
    uint8_t *list = storage_scratch(), ok = read_list(l);
    if (ok) memory_write(MEMORY_LISTS, LIST_AT(l), list, LIST_BYTES);
    lists_ready[l] = ok;
}
uint8_t saved_load_all(void)
{
    load_list(0);
    load_list(1);
    return lists_ready[0] && lists_ready[1];
}

/* The entry of the loaded list holding key, or SAVED_LIMIT. */
#ifdef OUIJA_HOST
static uint8_t find(const uint8_t *list, const uint8_t *key) __z88dk_callee
{
    uint8_t i;
    for (i = 0, list += 4; i < SAVED_LIMIT; i++, list += 8) if (!memcmp(list, key, 8)) return i;
    return SAVED_LIMIT;
}
#else
static uint8_t find(const uint8_t *list, const uint8_t *key) __naked __z88dk_callee
{
    (void)list; (void)key;
    __asm
        pop bc
        pop hl
        pop de
        push bc
        inc hl
        inc hl
        inc hl
        inc hl
        ld c, 0
    find_slot:
        push de
        ld b, 8
    find_byte:
        ld a, (de)
        cp (hl)
        jr nz, find_miss
        inc de
        inc hl
        djnz find_byte
        pop de
        ld l, c
        ret
    find_miss:
        inc hl
        djnz find_miss
        pop de
        inc c
        ld a, c
        cp 32
        jr nz, find_slot
        ld l, c
        ret
    __endasm;
}
#endif

static uint8_t list_has(uint8_t l, const char *id) __z88dk_callee
{
    uint8_t key[8];
    return lists_ready[l] && serial_pack(id, key) && find(list_load(l), key) < SAVED_LIMIT;
}
/* The file first, atomically; SRAM keeps the old list if that fails. RENAME may publish the
   new file although the call reports an error, so the file read back then decides. A file
   that cannot be read, or matches neither the old nor intended list, leaves the last known
   list read-only until the next load. */
static uint8_t list_change(uint8_t l, uint8_t at, const uint8_t *key) __z88dk_callee
{
    uint8_t *list, old[8], i, result = 0;
    if (lists_ready[l] != 1) return lists_ready[l];
    list = list_load(l);
    memcpy(list + 4 + at * 8u, key, 8);
    memcpy(list, list_magic[l], 4); list[SUM_AT] = checksum(list, SUM_AT);
    if (spxf_replace_atomic(list_files[l << 1], list_files[(l << 1) + 1], list, LIST_BYTES) != SPXN_OK) {
        if (!read_list(l)) return lists_ready[l] = SAVED_LIST_UNVERIFIED;
        for (i = 0; i < SAVED_LIMIT; ++i) {
            memory_read(MEMORY_LISTS, ENTRY_AT(l, i), old, 8);
            if (i == at) {
                if (!memcmp(list + 4 + i * 8u, key, 8)) result = 1;
                else if (memcmp(list + 4 + i * 8u, old, 8)) return lists_ready[l] = SAVED_LIST_UNVERIFIED;
            } else if (memcmp(list + 4 + i * 8u, old, 8)) return lists_ready[l] = SAVED_LIST_UNVERIFIED;
        }
        if (!result) return 0;
        memory_write(MEMORY_LISTS, LIST_AT(l), list, LIST_BYTES);
        return 1;
    }
    memory_write(MEMORY_LISTS, LIST_AT(l), list, LIST_BYTES);
    return 1;
}
uint8_t saved_ready(uint8_t l) __z88dk_fastcall { return l < 2 && lists_ready[l]; }
const char *saved_entry(uint8_t l, uint8_t index) __z88dk_callee
{
    uint8_t entry[8];
    if (!saved_ready(l) || index >= SAVED_LIMIT) return 0;
    memory_read(MEMORY_LISTS, ENTRY_AT(l, index), entry, 8);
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
    uint8_t at, key[8], *list;
    if (lists_ready[l] != 1) return lists_ready[l];
    if (!serial_pack(id, key) || !memcmp(key, no_serial, 8)) return 0;
    list = list_load(l);
    at = find(list, key);
    if (at < SAVED_LIMIT) return value ? 1 : list_change(l, at, no_serial);
    if (!value) return 1;
    at = find(list, no_serial);
    return at < SAVED_LIMIT ? list_change(l, at, key) : 0;
}
uint8_t saved_is_favorite(const char *id) __z88dk_fastcall { return list_has(0, id); }
uint8_t saved_set_favorite(const char *id, uint8_t value) __z88dk_callee { return list_set(0, id, value); }
/* Blocking matches the serial MATCH reports; MATCH does not authenticate it. */
uint8_t saved_is_blocked(const char *id) __z88dk_fastcall { return list_has(1, id); }
uint8_t saved_set_blocked(const char *id, uint8_t value) __z88dk_callee { return list_set(1, id, value); }
