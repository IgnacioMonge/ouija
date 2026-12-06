/* Persistent preference list loading, migration and atomic XFS writes (OVL_SAVED). GPL-2.0-only. */
#include "saved_internal.h"
#include "codec.h"
#include "spxf.h"
#include "spxn_rom.h"
#include "memory.h"
#include "storage_scratch.h"
#include "client_config.h"
#include <string.h>

#define OLD_BYTES 141u
#define OLD_LIMIT 8u
#define CFG_BYTES 8u
static const char *const list_files[] = {"/OUIJAZX.FAV", "/OUIJAZX.FTMP", "/OUIJAZX.BLK", "/OUIJAZX.BTMP"};
static const char list_magic[2][4] = {{'O','Z','F','2'}, {'O','Z','B','2'}};
static const char cfg_file[] = "/OUIJAZX.CFG", cfg_temp[] = "/OUIJAZX.CTMP";
static const char cfg_magic[4] = {'O', 'Z', 'C', '2'};
static const uint8_t no_serial[8];
OUIJA_STATIC_ASSERT(list_fits_scratch, LIST_BYTES <= STORAGE_SCRATCH_BYTES);
OUIJA_STATIC_ASSERT(compare_fits_scratch, LIST_BYTES + 8u <= STORAGE_SCRATCH_BYTES);
OUIJA_STATIC_ASSERT(saved_io_search_slots, SAVED_LIMIT == 32u);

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
        if (ok && spxf_read((uint8_t)fd, list + LIST_BYTES, 1) != 0) ok = 0;
        if (spxf_close((uint8_t)fd) != SPXN_OK) ok = 0;
        if (ok && !memcmp(list, list_magic[l], 3)) {
            if (done == LIST_BYTES && list[3] == '2') ok = checksum(list, SUM_AT) == list[SUM_AT];
            else ok = done == OLD_BYTES && list[3] == '1' && migrate(list);
        } else ok = 0;
    } else if (!ok || spxn_rom_error() != ROM_ERR_ENOENT) ok = 0;
    return ok;
}

static void load_list(uint8_t l) __z88dk_fastcall
{
    uint8_t *list = storage_scratch(), ok = read_list(l);
    if (ok) memory_write(MEMORY_LISTS, LIST_AT(l), list, LIST_BYTES);
    saved_ready_flags()[l] = ok;
}

uint8_t saved_load_all(void)
{
    uint8_t *ready = saved_ready_flags();
    load_list(0);
    load_list(1);
    return ready[0] && ready[1];
}

/* The file first, atomically; SRAM keeps the old list if that fails. RENAME may publish the
   new file although the call reports an error, so the file read back then decides. A file
   that cannot be read, or matches neither the old nor intended list, leaves the last known
   list read-only until the next load. */
static uint8_t list_change(uint8_t l, uint8_t at, const uint8_t *key) __z88dk_callee
{
    uint8_t *list, *entry, *old, result, *ready = saved_ready_flags();
    if (ready[l] != 1) return ready[l];
    list = list_load(l);
    entry = list + 4 + at * 8u;
    memcpy(entry, key, 8);
    memcpy(list, list_magic[l], 4); list[SUM_AT] = checksum(list, SUM_AT);
    if (spxf_replace_atomic(list_files[l << 1], list_files[(l << 1) + 1], list, LIST_BYTES) != SPXN_OK) {
        if (!read_list(l)) return ready[l] = SAVED_LIST_UNVERIFIED;
        /* Substitute the old entry so an exact payload comparison catches foreign edits. */
        old = list + LIST_BYTES;
        result = !memcmp(entry, key, 8);
        memory_read(MEMORY_LISTS, ENTRY_AT(l, at), old, 8);
        if (!result && memcmp(entry, old, 8)) goto unverified;
        memcpy(entry, old, 8);
        if (!memory_list_matches(l, list + 4)) goto unverified;
        if (!result) return 0;
        memcpy(entry, key, 8);
    }
    memory_write(MEMORY_LISTS, LIST_AT(l), list, LIST_BYTES);
    return 1;
unverified:
    return ready[l] = SAVED_LIST_UNVERIFIED;
}

uint8_t saved_remove(uint8_t l, uint8_t index) __z88dk_callee
{
    if (!saved_entry(l, index)) return 0;
    return list_change(l, index, no_serial);
}

static uint8_t list_set(uint8_t l, const char *id, uint8_t value) __z88dk_callee
{
    uint8_t at, key[8], *ready = saved_ready_flags();
    if (ready[l] != 1) return ready[l];
    if (!serial_pack(id, key) || !memcmp(key, no_serial, 8)) return 0;
    at = memory_find_key(l, key);
    if (at < SAVED_LIMIT) return value ? 1 : list_change(l, at, no_serial);
    if (!value) return 1;
    at = memory_find_key(l, no_serial);
    return at < SAVED_LIMIT ? list_change(l, at, key) : 0;
}

uint8_t saved_set_favorite(const char *id, uint8_t value) __z88dk_callee { return list_set(0, id, value); }
uint8_t saved_set_blocked(const char *id, uint8_t value) __z88dk_callee { return list_set(1, id, value); }

static int8_t default_utc_hours(void)
{
#if (OUIJA_UTC_OFFSET / 60) >= -12 && (OUIJA_UTC_OFFSET / 60) <= 14
    return (int8_t)(OUIJA_UTC_OFFSET / 60);
#else
    return 1;
#endif
}

static void cfg_defaults(SavedConfig *c) __z88dk_fastcall
{
    c->sound_mask = 0x1Fu;
    c->utc_hours = default_utc_hours();
    c->theme = 1u;
    c->startup = 0u;
    c->filter = 0u;
}

uint8_t saved_load_config(void)
{
    uint8_t *buf = storage_scratch();
    int16_t fd, n;
    uint16_t done = 0;
    uint8_t ok;
    memset(buf, 0, CFG_BYTES + 1u);
    ok = spxf_select_slot(0) == SPXN_OK;
    spxn_rom_error_clear();
    fd = ok ? spxf_open(cfg_file, SPXF_RDONLY, 0) : -1;
    if (fd >= 0) {
        while (done < CFG_BYTES) {
            n = spxf_read((uint8_t)fd, buf + done, CFG_BYTES - done);
            if (n < 0 || n > (int16_t)(CFG_BYTES - done)) { ok = 0; break; }
            if (!n) break;
            done += (uint16_t)n;
        }
        if (ok && spxf_read((uint8_t)fd, buf + CFG_BYTES, 1) != 0) ok = 0;
        if (spxf_close((uint8_t)fd) != SPXN_OK) ok = 0;
        if (ok && done == CFG_BYTES && !memcmp(buf, cfg_magic, 3) && checksum(buf, CFG_BYTES - 1u) == buf[CFG_BYTES - 1u]) {
            SavedConfig next;
            cfg_defaults(&next);
            next.sound_mask = buf[4] & 0x1Fu;
            if (buf[3] == '2') {
                int8_t tz = (int8_t)buf[5];
                uint8_t flags = buf[6];
                if (tz < -12 || tz > 14 || (flags & (uint8_t)~0x1Fu)) return 0;
                next.utc_hours = tz;
                next.theme = (uint8_t)((flags & 3u) + 1u);
                next.startup = (uint8_t)((flags >> 2) & 3u);
                next.filter = (uint8_t)((flags >> 4) & 1u);
            } else if (buf[3] != '1') return 0;
            *saved_config_data() = next;
            return 1;
        }
        return 0;
    }
    if (ok && spxn_rom_error() == ROM_ERR_ENOENT) {
        cfg_defaults(saved_config_data());
        return 1;
    }
    return 0;
}

uint8_t saved_save_config(const SavedConfig *cfg) __z88dk_fastcall
{
    uint8_t *buf = storage_scratch();
    SavedConfig next;
    next.sound_mask = cfg->sound_mask & 0x1Fu;
    next.utc_hours = (cfg->utc_hours >= -12 && cfg->utc_hours <= 14) ? cfg->utc_hours : default_utc_hours();
    next.theme = (cfg->theme >= 1u && cfg->theme <= 4u) ? cfg->theme : 1u;
    next.startup = cfg->startup <= 3u ? cfg->startup : 0u;
    next.filter = cfg->filter ? 1u : 0u;
    memcpy(buf, cfg_magic, 4);
    buf[4] = next.sound_mask;
    buf[5] = (uint8_t)next.utc_hours;
    buf[6] = (uint8_t)(((next.theme - 1u) & 3u) | ((next.startup & 3u) << 2) | (next.filter << 4));
    buf[7] = checksum(buf, CFG_BYTES - 1u);
    if (spxf_select_slot(0) != SPXN_OK) return 0;
    if (spxf_replace_atomic(cfg_file, cfg_temp, buf, CFG_BYTES) != SPXN_OK) return 0;
    *saved_config_data() = next;
    return 1;
}
