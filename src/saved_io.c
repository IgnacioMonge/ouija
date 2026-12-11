/* Persistent preference list loading, migration and atomic XFS writes (OVL_SAVED). GPL-2.0-only. */
#include "saved_internal.h"
#include "codec.h"
#include "spxf.h"
#include "spxn_rom.h"
#include "memory.h"
#include "storage_scratch.h"
#include "client_config.h"
#include <string.h>
#include <stddef.h>

#define OLD_BYTES 141u
#define OLD_LIMIT 8u
#define CFG_BYTES 8u
static const char *const list_files[] = {"/OUIJAZX.FAV", "/OUIJAZX.FTMP", "/OUIJAZX.BLK", "/OUIJAZX.BTMP"};
static const char list_magic[2][4] = {{'O','Z','F','2'}, {'O','Z','B','2'}};
static const char cfg_file[] = "/OUIJAZX.CFG", cfg_temp[] = "/OUIJAZX.CTMP";
static const char name_file[] = "/OUIJAZX.NAM", name_temp[] = "/OUIJAZX.NTMP";
static const char cfg_magic[4] = {'O', 'Z', 'C', '2'};
static const uint8_t no_serial[8];
static void remove_friend_name(uint8_t index) __z88dk_fastcall;
static uint8_t store_config_record(const uint8_t *record) __z88dk_fastcall;
OUIJA_STATIC_ASSERT(list_fits_scratch, LIST_BYTES <= STORAGE_SCRATCH_BYTES);
OUIJA_STATIC_ASSERT(compare_fits_scratch, LIST_BYTES + 8u <= STORAGE_SCRATCH_BYTES);
OUIJA_STATIC_ASSERT(saved_io_search_slots, SAVED_LIMIT == 32u);
#if (OUIJA_UTC_OFFSET / 60) >= -12 && (OUIJA_UTC_OFFSET / 60) <= 14
#define DEFAULT_UTC_HOURS (OUIJA_UTC_OFFSET / 60)
#else
#define DEFAULT_UTC_HOURS 0
#endif

/* The host tests compile the C below; the cartridge runs the ASM after it, routine by routine. */
#ifdef OUIJA_HOST
/* The list in the scratch, borrowed until the next history read or list call. */
static uint8_t *list_load(uint8_t l) __z88dk_fastcall
{
    uint8_t *list = storage_scratch();
    memory_read(MEMORY_LISTS, LIST_AT(l), list, LIST_BYTES);
    return list;
}

static uint8_t checksum(const uint8_t *data, uint16_t size) __z88dk_callee
{
    uint8_t result = 0;
    while (size--) result ^= *data++;
    return result;
}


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
    saved_clear_friend_cache();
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
    if (!l) saved_cache_friend(at, 0);
    if (!l && key == no_serial) remove_friend_name(at);
    return 1;
unverified:
    return ready[l] = SAVED_LIST_UNVERIFIED;
}

/* A list edited outside may repeat a serial: it leaves with every copy, one file write each. */
static uint8_t list_set(uint8_t l, const char *id, uint8_t value) __z88dk_callee
{
    uint8_t at, key[8], *ready = saved_ready_flags();
    if (ready[l] != 1) return ready[l];
    if (!serial_pack(id, key) || !memcmp(key, no_serial, 8)) return 0;
    for (;;) {
        at = memory_find_key(l, key);
        if (at >= SAVED_LIMIT) break;
        if (value) return 1;
        at = list_change(l, at, no_serial);
        if (at != 1) return at;
    }
    if (!value) return 1;
    at = memory_find_key(l, no_serial);
    return at < SAVED_LIMIT ? list_change(l, at, key) : 0;
}

uint8_t saved_remove(uint8_t l, uint8_t index) __z88dk_callee
{
    const char *id = saved_entry(l, index);
    return id ? list_set(l, id, 0) : 0;
}

uint8_t saved_set_favorite(const char *id, uint8_t value) __z88dk_callee { return list_set(0, id, value); }
uint8_t saved_set_blocked(const char *id, uint8_t value) __z88dk_callee { return list_set(1, id, value); }

static int8_t default_utc_hours(void) { return (int8_t)DEFAULT_UTC_HOURS; }

static void cfg_defaults(SavedConfig *c) __z88dk_fastcall
{
    c->sound_mask = 0x1Fu;
    c->utc_hours = default_utc_hours();
    c->theme = 1u;
    c->startup = 0u;
    c->filter = 0u;
    c->hide_logo = 0u;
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
            /* As sound_set_mask reads it: a category without SOUNDS, or SOUNDS alone, is silence. */
            if (!(next.sound_mask & 1u) || next.sound_mask == 1u) next.sound_mask = 0;
            if (buf[3] == '2') {
                int8_t tz = (int8_t)buf[5];
                uint8_t flags = buf[6];
                if (tz < -12 || tz > 14 || (flags & (uint8_t)~0x3Fu)) return 0;
                next.utc_hours = tz;
                next.theme = (uint8_t)((flags & 3u) + 1u);
                next.startup = (uint8_t)((flags >> 2) & 3u);
                next.filter = (uint8_t)((flags >> 4) & 1u);
                next.hide_logo = (uint8_t)((flags >> 5) & 1u);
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
    next.hide_logo = cfg->hide_logo ? 1u : 0u;
    memcpy(buf, cfg_magic, 4);
    buf[4] = next.sound_mask;
    buf[5] = (uint8_t)next.utc_hours;
    buf[6] = (uint8_t)(((next.theme - 1u) & 3u) | ((next.startup & 3u) << 2) | (next.filter << 4) | (next.hide_logo << 5));
    buf[7] = checksum(buf, CFG_BYTES - 1u);
    if (spxf_select_slot(0) != SPXN_OK) return 0;
    {
        uint8_t result = store_config_record(buf);
        if (result != 1) return result;
    }
    *saved_config_data() = next;
    return 1;
}

#else
OUIJA_STATIC_ASSERT(saved_io_layout, LIST_BYTES == 261u && MEMORY_LISTS == 0 && MEMORY_LISTS_AT == 2688u &&
    OLD_BYTES == 141u && OLD_LIMIT == 8u && CFG_BYTES == 8u && SAVED_LIST_UNVERIFIED == 2);
OUIJA_STATIC_ASSERT(saved_io_sdk, SPXN_OK == 0 && SPXF_RDONLY == 1 && ROM_ERR_ENOENT == 2);
OUIJA_STATIC_ASSERT(saved_io_config, sizeof(SavedConfig) == 6u && offsetof(SavedConfig, sound_mask) == 0u &&
    offsetof(SavedConfig, utc_hours) == 1u && offsetof(SavedConfig, theme) == 2u &&
    offsetof(SavedConfig, startup) == 3u && offsetof(SavedConfig, filter) == 4u && offsetof(SavedConfig, hide_logo) == 5u);
static const SavedConfig cfg_default = {0x1Fu, DEFAULT_UTC_HOURS, 1u, 0u, 0u, 0u};

/* The pieces the routines below share.
   sum_bytes: HL = data, BC = size: D = their XOR, HL = the byte after them.
   cmp8: Z when the 8 bytes at DE and HL are equal (cmp_bytes: B of them).
   list_at: A = list: HL = its offset in the lists region. Keeps BC and DE.
   at_entry: HL = a list, B = entry: HL = that entry.
   ready_at: C = list: HL = its ready flag, A = the flag. Keeps BC.
   list_io: A = list, carry set to write the scratch to SRAM and clear to read it: HL = scratch. */
static void saved_pieces(void) __naked
{
    __asm
    sum_bytes:
        ld d, 0
    sum_loop:
        ld a, b
        or c
        ret z
        ld a, (hl)
        xor d
        ld d, a
        inc hl
        dec bc
        jr sum_loop
    cmp8:
        ld b, 8
    cmp_bytes:
        ld a, (de)
        cp (hl)
        ret nz
        inc de
        inc hl
        djnz cmp_bytes
        ret
    list_at:
        ld hl, 2688
        or a
        ret z
        ld hl, 2949
        ret
    at_entry:
        ld e, b
        ld d, 0
        ex de, hl
        add hl, hl
        add hl, hl
        add hl, hl
        add hl, de
        ld de, 4
        add hl, de
        ret
    ready_at:
        push bc
        call _saved_ready_flags
        pop bc
        ld e, c
        ld d, 0
        add hl, de
        ld a, (hl)
        ret
    list_io:
        push af
        call list_at
        push hl
        call _storage_scratch
        pop de
        pop af
        push hl
        ld bc, 261
        push bc
        push hl
        push de
        ld b, 0
        push bc
        inc sp
        jr c, li_write
        call _memory_read
        pop hl
        ret
    li_write:
        call _memory_write
        pop hl
        ret
    __endasm;
}

/* file_read: HL = path, BC = the size of a whole file, DE = bytes of the scratch to clear first.
   A = 1: the file is in the scratch, BC = its bytes, and it ends there. A = 2: no such file.
   A = 0: slot 0, the file or its end could not be read. Without slot 0 the file state is
   unknown; only ENOENT is an absent file. */
static void saved_file(void) __naked
{
    __asm
    file_read:
        push hl
        push bc
        push de
        call _storage_scratch
        pop bc
        push hl
        ld (hl), 0
        ld d, h
        ld e, l
        inc de
        dec bc
        ldir
        ld l, 0
        call _spxf_select_slot
        ld a, h
        or l
        push af
        call _spxn_rom_error_clear
        pop af
        jp nz, fr_fail
        ld hl, 4
        add hl, sp
        ld e, (hl)
        inc hl
        ld d, (hl)
        ld hl, 0
        push hl
        inc hl
        push hl
        push de
        call _spxf_open
        bit 7, h
        jr nz, fr_absent
        ld a, l                 ; the descriptor
        pop de                  ; the next byte to fill
        pop bc                  ; bytes left
        pop hl
        push bc
    fr_more:
        ld h, a
        ld a, b
        or c
        ld a, h
        jr z, fr_probe
        push af
        push de
        push bc
        push bc
        push de
        push af
        inc sp
        call _spxf_read
        pop bc
        pop de
        bit 7, h
        jr nz, fr_bad
        push hl
        ld a, c
        sub l
        ld a, b
        sbc a, h
        pop hl
        jr c, fr_bad            ; more than was asked for
        ld a, h
        or l
        jr z, fr_short
        ex de, hl
        add hl, de
        ex de, hl
        ld a, c
        sub l
        ld c, a
        ld a, b
        sbc a, h
        ld b, a
        pop af
        jr fr_more
    fr_short:
        pop af
    fr_probe:                   ; a longer file is not this file: one more byte must not come
        push bc
        ex de, hl
        add hl, bc
        ld de, 1
        push af
        push de
        push hl
        push af
        inc sp
        call _spxf_read
        ld a, h
        or l
        ld e, 1
        jr z, fr_ended
        dec e
    fr_ended:
        pop af
        jr fr_close
    fr_bad:
        pop af
        push bc
        ld e, 0
    fr_close:                   ; A = descriptor, E = read so far
        push de
        ld l, a
        call _spxf_close
        pop de
        ld a, h
        or l
        jr z, fr_closed
        ld e, 0
    fr_closed:
        pop bc
        pop hl
        or a
        sbc hl, bc
        ld b, h
        ld c, l
        ld a, e
        ret
    fr_absent:
        call _spxn_rom_error
        ld a, l
        cp 2
        ld a, 2
        jr z, fr_out
    fr_fail:
        xor a
    fr_out:
        pop hl
        pop hl
        pop hl
        ret
    __endasm;
}

/* migrate: HL = an OZF1/OZB1 list; A = 1 and NZ once each serial, upper or lower case, is
   packed in its slot, in place. Each 8-byte destination is at or behind its 17-byte source. */
static void saved_migrate(void) __naked
{
    __asm
    migrate:
        push hl
        ld bc, 141
        call sum_bytes
        pop hl
        ld a, d
        or a
        jr nz, mg_bad
        ld de, 4
        add hl, de
        ld d, h
        ld e, l
        ld b, 8
    mg_entry:
        push bc
        push hl
        push de
        ld bc, 16
        add hl, bc
        ld a, (hl)
        or a
        jr nz, mg_fail
        pop de
        pop hl
        push hl
        push de
        ld a, (hl)
        or a
        jr z, mg_empty
        ld b, 16
    mg_case:
        ld a, (hl)
        cp 65
        jr c, mg_kept
        cp 71
        jr nc, mg_kept
        add a, 32
        ld (hl), a
    mg_kept:
        inc hl
        djnz mg_case
        pop de
        pop hl
        push hl
        push de
        push de
        push hl
        call _serial_pack
        ld a, l
        or a
        jr z, mg_fail
        jr mg_next
    mg_empty:
        ld b, 8
    mg_zero:
        ld (de), a
        inc de
        djnz mg_zero
    mg_next:
        pop hl
        ld bc, 8
        add hl, bc
        ex de, hl
        pop hl
        ld c, 17
        add hl, bc
        pop bc
        djnz mg_entry
        ld h, d
        ld l, e
        ld (hl), 0
        inc de
        ld bc, 192
        ldir
        ld a, 1
        or a
        ret
    mg_fail:
        pop de
        pop hl
        pop bc
    mg_bad:
        xor a
        ret
    __endasm;
}

/* read_list: A = list. The file into the scratch, checked: A = 1 and NZ when it holds a valid
   list (or none exists).
   load_list: A = list. The checked file into SRAM, and its ready flag. */
static void saved_read(void) __naked
{
    __asm
    read_list:
        push af
        add a, a
        add a, a
        ld e, a
        ld d, 0
        ld hl, _list_files
        add hl, de
        ld a, (hl)
        inc hl
        ld h, (hl)
        ld l, a
        ld bc, 261
        ld d, b
        ld e, c
        call file_read
        pop de                  ; D = list
        dec a
        jr z, rl_check
        dec a
        jr z, rl_none
        xor a
        ret
    rl_none:
        inc a
        ret
    rl_check:                   ; BC = bytes read
        push bc
        push de
        call _storage_scratch
        pop de
        push hl
        ex de, hl
        ld a, h
        add a, a
        add a, a
        ld l, a
        ld h, 0
        ld bc, _list_magic
        add hl, bc
        ld b, 3
        call cmp_bytes
        ld a, (de)              ; the format digit
        pop hl
        pop bc
        jr nz, rl_no
        cp 50
        jr nz, rl_old
        ld a, b
        dec a
        jr nz, rl_no
        ld a, c
        cp 5
        jr nz, rl_no
        ld bc, 260
        call sum_bytes
        ld a, d
        cp (hl)
        jr nz, rl_no
        ld a, 1
        or a
        ret
    rl_old:
        cp 49
        jr nz, rl_no
        ld a, b
        or a
        jr nz, rl_no
        ld a, c
        cp 141
        jp z, migrate
    rl_no:
        xor a
        ret
    load_list:
        push af
        call read_list
        pop bc
        push af
        push bc
        ld a, b
        scf
        call nz, list_io
        call _saved_ready_flags
        pop bc
        pop af
        ld e, b
        ld d, 0
        add hl, de
        ld (hl), a
        ret
    __endasm;
}

uint8_t saved_load_all(void) __naked
{
    __asm
        call _saved_clear_friend_cache
        xor a
        call load_list
        ld a, 1
        call load_list
        call _saved_ready_flags
        ld a, (hl)
        or a
        jr z, la_no
        inc hl
        ld a, (hl)
        or a
        jr z, la_no
        ld a, 1
    la_no:
        ld l, a
        ret
    __endasm;
}

/* list_change: C = list, B = entry, HL = the key to put there: A = the result.
   The file first, atomically; SRAM keeps the old list if that fails. RENAME may publish the
   new file although the call reports an error, so the file read back then decides. A file
   that cannot be read, or matches neither the old nor intended list, leaves the last known
   list read-only until the next load. */
static void saved_change(void) __naked
{
    __asm
    list_change:
        push hl
        push bc
        call ready_at
        dec a
        jr z, lc_ready
        inc a
        jp lc_out
    lc_ready:
        ld a, c
        or a
        call list_io
        pop bc
        push bc
        call at_entry
        ex de, hl
        ld hl, 2
        add hl, sp
        ld a, (hl)
        inc hl
        ld h, (hl)
        ld l, a
        ld bc, 8
        ldir
        call _storage_scratch
        ex de, hl
        pop bc
        push bc
        ld a, c
        add a, a
        add a, a
        ld l, a
        ld h, 0
        ld bc, _list_magic
        add hl, bc
        ld bc, 4
        push de
        ldir
        pop hl
        push hl
        ld bc, 260
        call sum_bytes
        ld (hl), d
        pop de
        ld hl, 261
        push hl
        push de
        ld hl, 4
        add hl, sp
        ld a, (hl)
        add a, a
        add a, a
        ld l, a
        ld h, 0
        ld de, _list_files
        add hl, de
        ld e, (hl)
        inc hl
        ld d, (hl)
        inc hl
        ld a, (hl)
        inc hl
        ld h, (hl)
        ld l, a
        push hl
        push de
        call _spxf_replace_atomic
        ld a, h
        or l
        jp z, lc_store
        pop bc
        push bc
        ld a, c
        call read_list
        jp z, lc_unverified
        call _storage_scratch
        pop bc
        push bc
        call at_entry
        push hl                 ; the entry as the file has it
        ex de, hl
        ld hl, 4
        add hl, sp
        ld a, (hl)
        inc hl
        ld h, (hl)
        ld l, a
        call cmp8
        ld a, 0
        jr nz, lc_other
        inc a
    lc_other:
        push af                 ; A = 1: the file has the key
        call _storage_scratch
        ld de, 261
        add hl, de
        push hl                 ; the old entry goes after the list
        ld de, 8
        push de
        push hl
        ld hl, 10
        add hl, sp
        ld c, (hl)
        inc hl
        ld b, (hl)
        ld a, c
        call list_at
        call at_entry
        push hl
        xor a
        push af
        inc sp
        call _memory_read
        pop de
        pop af
        pop hl
        push af
        push hl
        push de
        or a
        jr nz, lc_known
        call cmp8
        jr nz, lc_drop3
    lc_known:                   ; with the old entry back, an exact comparison catches foreign edits
        pop hl
        pop de
        push de
        ld bc, 8
        ldir
        call _storage_scratch
        ld de, 4
        add hl, de
        push hl
        ld hl, 6
        add hl, sp
        ld a, (hl)
        push af
        inc sp
        call _memory_list_matches
        ld a, l
        or a
        jr z, lc_drop2
        pop de
        pop af
        or a
        jr z, lc_out
        ld hl, 2
        add hl, sp
        ld a, (hl)
        inc hl
        ld h, (hl)
        ld l, a
        ld bc, 8
        ldir
    lc_store:
        pop bc
        push bc
        ld a, c
        scf
        call list_io
        pop bc                  ; favourite slot B, list C
        pop hl                  ; the key written
        push hl
        push bc
        ld a,c
        or a
        jr nz,lc_success
        push hl
        push bc
        ld hl,0
        push hl
        ld a,b
        push af
        inc sp
        call _saved_cache_friend
        pop bc
        pop hl
        ld de,_no_serial
        or a
        sbc hl,de
        jr nz,lc_success
        ld l,b
        call _remove_friend_name
    lc_success:
        ld a, 1
        jr lc_out
    lc_drop3:
        pop hl
    lc_drop2:
        pop hl
        pop hl
    lc_unverified:
        pop bc
        push bc
        call ready_at
        ld a, 2
        ld (hl), a
    lc_out:
        pop bc
        pop bc
        ret
    __endasm;
}

uint8_t saved_remove(uint8_t l, uint8_t index) __naked __z88dk_callee
{
    (void)l; (void)index;
    __asm
        pop hl
        pop bc                  ; C = list, B = entry
        push hl
        push bc
        push bc
        call _saved_entry
        pop bc
        ld a, h
        or l
        ret z                   ; HL = 0: no entry there
        ld b, 0                 ; by its serial, so every copy of it goes
        call list_set
        ld l, a
        ret
    __endasm;
}

/* list_set: C = list, HL = serial text, B = nonzero to add it and 0 to take it out: A = result.
   A list edited outside may repeat a serial: it leaves with every copy, one file write each. */
static void saved_set(void) __naked
{
    __asm
    list_set:
        push hl
        push bc
        call ready_at
        pop bc
        pop de
        dec a
        jr z, ls_ready
        inc a
        ret
    ls_ready:
        ld hl, -8
        add hl, sp
        ld sp, hl               ; the packed serial
        push bc
        push hl
        push hl
        push de
        call _serial_pack
        ld a, l
        or a
        pop hl
        jr z, ls_zero
        push hl
        ld de, _no_serial
        call cmp8
        pop hl
        jr z, ls_zero
    ls_find:
        pop bc
        push bc
        push hl
        push hl
        ld a, c
        push af
        inc sp
        call _memory_find_key
        ld a, l
        pop hl
        pop bc
        push bc
        cp 32
        jr nc, ls_absent
        inc b
        dec b
        jr nz, ls_one
        ld b, a
        ld hl, _no_serial
        call list_change
        cp 1
        jr nz, ls_out
        ld hl, 2
        add hl, sp              ; the packed serial again, for its next copy
        jr ls_find
    ls_absent:
        inc b
        dec b
        jr z, ls_one
        push hl
        ld hl, _no_serial
        push hl
        ld a, c
        push af
        inc sp
        call _memory_find_key
        ld a, l
        pop hl
        pop bc
        push bc
        cp 32
        jr nc, ls_zero
        ld b, a
        call list_change
        jr ls_out
    ls_one:
        ld a, 1
        jr ls_out
    ls_zero:
        xor a
    ls_out:
        ld hl, 10
        add hl, sp
        ld sp, hl
        ret
    __endasm;
}

uint8_t saved_set_favorite(const char *id, uint8_t value) __naked __z88dk_callee
{
    (void)id; (void)value;
    __asm
        ld c, 0
    ss_list:
        pop de
        pop hl
        dec sp
        pop af
        push de
        ld b, a
        call list_set
        ld l, a
        ret
    __endasm;
}

uint8_t saved_set_blocked(const char *id, uint8_t value) __naked __z88dk_callee
{
    (void)id; (void)value;
    __asm
        ld c, 1
        jr ss_list
    __endasm;
}

/* A missing file is the defaults. OZC1 has only the sound mask; OZC2 adds the time zone and
   one byte with theme, startup state, filter and hide-logo. A bad field refuses the whole file. */
uint8_t saved_load_config(void) __naked
{
    __asm
        ld hl, _cfg_file
        ld bc, 8
        ld de, 9
        call file_read
        cp 2
        jp z, lg_default
        dec a
        jr nz, lg_no
        ld a, b
        or a
        jr nz, lg_no
        ld a, c
        cp 8
        jr nz, lg_no
        call _storage_scratch
        push hl
        ld de, _cfg_magic
        ld b, 3
        call cmp_bytes
        pop hl
        jr nz, lg_no
        push hl
        ld bc, 7
        call sum_bytes
        ld a, d
        cp (hl)
        pop hl
        jr nz, lg_no
        inc hl
        inc hl
        inc hl
        ld a, (hl)              ; the format digit
        inc hl
        ld b, (hl)              ; sound mask
        inc hl
        ld c, (hl)              ; time zone
        inc hl
        ld d, (hl)              ; theme, startup, filter
        cp 50
        jr z, lg_two
        cp 49
        jr nz, lg_no
        ld a, (_cfg_default+1)
        ld c, a
        ld d, 0
        jr lg_store
    lg_no:                      ; here, within reach of every refusal
        ld l, 0
        ret
    lg_two:
        ld a, c
        add a, 12
        cp 27
        jr nc, lg_no
        ld a, d
        and 0xC0
        jr nz, lg_no
    lg_store:
        push bc
        push de
        call _saved_config_data
        pop de
        pop bc
        ld a, b
        and 31
        bit 0, a                    ; as sound_set_mask reads it: a category without SOUNDS,
        jr z, lg_mute               ; or SOUNDS alone, is silence
        cp 2
        jr nc, lg_mask
    lg_mute:
        xor a
    lg_mask:
        ld (hl), a
        inc hl
        ld (hl), c
        inc hl
        ld a, d
        and 3
        inc a
        ld (hl), a
        inc hl
        ld a, d
        rrca
        rrca
        and 3
        ld (hl), a
        inc hl
        ld a, d
        rrca
        rrca
        rrca
        rrca
        and 1
        ld (hl), a
        inc hl
        ld a, d
        rlca
        rlca
        rlca
        and 1
        ld (hl), a
        ld l, 1
        ret
    lg_default:
        call _saved_config_data
        ex de, hl
        ld hl, _cfg_default
        ld bc, 6
        ldir
        ld l, 1
        ret
    __endasm;
}

/* Out-of-range fields are saved as their defaults; the live settings change once the file has them. */
uint8_t saved_save_config(const SavedConfig *cfg) __naked __z88dk_fastcall
{
    (void)cfg;
    __asm
        ld a, (hl)
        and 31
        ld b, a                 ; sound mask
        inc hl
        ld a, (hl)
        inc hl
        ld c, a                 ; time zone
        add a, 12
        cp 27
        jr c, sc_zone
        ld a, (_cfg_default+1)
        ld c, a
    sc_zone:
        ld a, (hl)
        inc hl
        dec a
        cp 4
        jr c, sc_theme
        xor a
    sc_theme:
        inc a
        ld d, a                 ; theme
        ld a, (hl)
        inc hl
        cp 4
        jr c, sc_startup
        xor a
    sc_startup:
        ld e, a                 ; startup state
        ld a, (hl)
        or a
        jr z, sc_filter
        ld a, 1
    sc_filter:
        push bc
        ld c, a                 ; filter and hide-logo flags, before their shift by four
        inc hl
        ld a, (hl)
        or a
        ld a, c
        pop bc
        jr z, sc_logo
        or 2
    sc_logo:
        push af
        push de
        push bc
        call _storage_scratch
        push hl
        ex de, hl
        ld hl, _cfg_magic
        ld bc, 4
        ldir
        ld hl, 2
        add hl, sp
        ld c, (hl)
        inc hl
        ld b, (hl)
        inc hl
        ld a, b
        ld (de), a
        inc de
        ld a, c
        ld (de), a
        inc de
        ld c, (hl)              ; startup state
        inc hl
        ld b, (hl)              ; theme
        inc hl
        inc hl
        ld a, (hl)              ; filter
        add a, a
        add a, a
        or c
        add a, a
        add a, a
        ld c, a
        ld a, b
        dec a
        and 3
        or c
        ld (de), a
        pop hl
        push hl
        ld bc, 7
        call sum_bytes
        ld (hl), d
        ld l, 0
        call _spxf_select_slot
        ld a, h
        or l
        jr nz, sc_fail
        pop de
        ex de,hl
        call _store_config_record
        ld a,l
        dec a
        jr nz, sc_kept
        call _saved_config_data
        pop bc
        ld (hl), b
        inc hl
        ld (hl), c
        inc hl
        pop de
        ld (hl), d
        inc hl
        ld (hl), e
        inc hl
        pop af
        ld b, a
        and 1
        ld (hl), a
        inc hl
        ld a, b
        rrca
        and 1
        ld (hl), a
        ld l, 1
        ret
    sc_fail:
        pop hl
        ld l,0
    sc_kept:
        ld a,l
        pop hl
        pop hl
        pop hl
        ld l,a
        ret
    __endasm;
}
#endif

/* The NUL is part of the record. An empty record with a NUL selects the cartridge name. */
static uint8_t name_size(const char *text) __z88dk_fastcall
{
    uint8_t i;
    for (i = 0; i < 13; ++i) {
        uint8_t ch = text[i];
        if (!ch) return i + 1;
        if (ch < 32 || ch > 126 || ch == '"' || ch == '\\') return 0;
    }
    return 0;
}

#ifdef OUIJA_HOST
/* 255 is a known absent file; zero is unreadable or an invalid empty record. */
static uint8_t read_record(const char *path, uint8_t limit) __z88dk_callee
{
    uint8_t *buf = storage_scratch(), used = 0;
    int16_t fd, got;
    if (spxf_select_slot(0) != SPXN_OK) return 0;
    spxn_rom_error_clear();
    fd = spxf_open(path, SPXF_RDONLY, 0);
    if (fd < 0) return spxn_rom_error() == ROM_ERR_ENOENT ? 255u : 0u;
    while (used <= limit) {
        got = spxf_read((uint8_t)fd, buf + used, limit + 1 - used);
        if (!got) break;
        if (got < 0 || got > limit + 1 - used) { used = 0; break; }
        used += (uint8_t)got;
    }
    return spxf_close((uint8_t)fd) == SPXN_OK && used <= limit ? used : 0;
}
#else
static uint8_t read_record(const char *path, uint8_t limit) __naked __z88dk_callee
{
    (void)path; (void)limit;
    __asm
        pop de
        pop hl                  ; path
        dec sp
        pop bc                  ; B = limit
        push de
        ld c,b
        ld b,0
        ld d,b
        ld e,c
        inc de                  ; clear room for the EOF probe

        call file_read
        cp 2
        ld l,255
        ret z
        dec a
        ld l, 0
        ret nz
        ld l, c
        ret
    __endasm;
}
#endif

/* A RENAME error may arrive after publication; compare the exact record read back. */
static uint8_t store_config_record(const uint8_t *record) __z88dk_fastcall
{
    uint8_t expected[CFG_BYTES], *published, i, sum = 0;
    memcpy(expected, record, CFG_BYTES);
    if (spxf_replace_atomic(cfg_file, cfg_temp, record, CFG_BYTES) == SPXN_OK) return 1;
    i = read_record(cfg_file, CFG_BYTES);
    if (i == 255u) return 0;
    if (i != CFG_BYTES) return SAVED_LIST_UNVERIFIED;
    published = storage_scratch();
    for (i = 0; i < CFG_BYTES; ++i) sum ^= published[i];
    if (sum || memcmp(published, cfg_magic, 3) ||
        (published[3] != '1' &&
         (published[3] != '2' || (published[6] & 0xC0u) ||
          (int8_t)published[5] < -12 || (int8_t)published[5] > 14)))
        return SAVED_LIST_UNVERIFIED;
    return !memcmp(published, expected, CFG_BYTES);
}

const char *saved_load_name(void)
{
    uint8_t size = read_record(name_file, 13);
    char *text = (char *)storage_scratch();
    return size && size <= 13u && !text[size - 1] && name_size(text) == size ? text : NULL;
}

uint8_t saved_store_name(const char *text) __z88dk_fastcall
{
    uint8_t size = name_size(text);
    char expected[13];
    const char *published;
    if (!size || spxf_select_slot(0) != SPXN_OK) return 0;
    memcpy(expected, text, size);
    if (spxf_replace_atomic(name_file, name_temp, text, size) == SPXN_OK) return 1;
    size = read_record(name_file, 13);
    if (size == 255u) return 0;
    published = (const char *)storage_scratch();
    if (!size || name_size(published) != size) return SAVED_LIST_UNVERIFIED;
    return !strcmp(published, expected);
}

/* One short filename per favourite slot. The full binary serial binds the name to its
   owner even after an interrupted removal or a list edited by an older client. */
#define FRIEND_BYTES 22u  /* serial[8], display name[13] including NUL, XOR */
static void friend_path(char *path, uint8_t index) __z88dk_callee
{
    strcpy(path, "/OZFR00.NAM");
    path[5] += index >> 4;
    path[6] = "0123456789ABCDEF"[index & 15u];
}

static void remove_friend_name(uint8_t index) __z88dk_fastcall
{
    char path[12];
    friend_path(path, index);
    if (spxf_select_slot(0) == SPXN_OK) spxf_unlink(path);
}

static uint8_t friend_sum(const uint8_t *record) __z88dk_fastcall
{
    uint8_t i, sum = 0;
    for (i = 0; i < FRIEND_BYTES - 1; ++i) sum ^= record[i];
    return sum;
}

const char *saved_friend_name(uint8_t index) __z88dk_fastcall
{
    uint8_t *record = storage_scratch(), key[8], i;
    char path[12];
    if (index >= SAVED_LIMIT || !saved_ready(0)) return NULL;
    friend_path(path, index);
    if (read_record(path, FRIEND_BYTES) != FRIEND_BYTES || !record[8] || record[20] ||
        record[21] != friend_sum(record)) return NULL;
    memory_read(MEMORY_LISTS, ENTRY_AT(0, index), key, 8);
    if (memcmp(record, key, 8) || !memcmp(key, no_serial, 8)) return NULL;
    for (i = 8; record[i]; ++i) if (record[i] < 32 || record[i] > 126) return NULL;
    saved_cache_friend(index, (char *)record + 8);
    return (char *)record + 8;
}

uint8_t saved_store_friend(const char *serial, const char *name) __z88dk_callee
{
    uint8_t *record = storage_scratch(), expected[FRIEND_BYTES], index;
    char path[12];
    if (saved_ready(0) != 1 || !serial_pack(serial, record) || !memcmp(record, no_serial, 8) ||
        !name || !*name) return 0;
    index = memory_find_key(0, record);
    if (index >= SAVED_LIMIT || spxf_select_slot(0) != SPXN_OK) return 0;
    friend_path(path, index);
    strncpy((char *)record + 8, name, 12);
    record[20] = 0;
    record[21] = friend_sum(record);
    memcpy(expected, record, FRIEND_BYTES);
    if (spxf_replace_atomic(path, "/OZFR.TMP", record, FRIEND_BYTES) != SPXN_OK &&
        (read_record(path, FRIEND_BYTES) != FRIEND_BYTES || memcmp(record, expected, FRIEND_BYTES)))
        return 0;
    saved_cache_friend(index, (char *)expected + 8);
    return 1;
}
