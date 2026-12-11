/* Spectranext XFS favourite and blocked lists. GPL-2.0-only. */
#include "saved_internal.h"
#include "codec.h"
#include "memory.h"
#include <string.h>

/* List 0 = favourites, 1 = blocked devices: magic, SAVED_LIMIT 8-byte serials (all zero when
   free), XOR of everything before it. Files of the first format (OZF1/OZB1: eight hex serials
   with their NULs, 141 bytes) are read once and saved in this one at the next change.
   Each list lives in the lists region (Memoria) exactly as its file holds it; an edit works on
   Persistencia's scratch and reaches SRAM only once the file has it. */
OUIJA_STATIC_ASSERT(saved_search_slots, SAVED_LIMIT == 32u);
static uint8_t lists_ready[2];
static SavedConfig cfg = {0x1Fu, 1, 1, 0, 0, 0};
static char entry_text[17];
static const uint8_t no_serial[8];

uint8_t *saved_ready_flags(void) { return lists_ready; }
SavedConfig *saved_config_data(void) { return &cfg; }
const SavedConfig *saved_config(void) { return &cfg; }

void saved_cache_friend(uint8_t index, const char *name) __z88dk_callee
{
    static const char blank[13];
    memory_write(MEMORY_LISTS, MEMORY_FRIEND_NAMES_AT + index * 13u, name ? name : blank, 13);
}

void saved_clear_friend_cache(void)
{
    uint8_t i;
    for (i = 0; i < SAVED_LIMIT; ++i) saved_cache_friend(i, 0);
}

const char *saved_cached_friend(const char *serial) __z88dk_fastcall
{
    uint8_t key[8], index;
    if (!saved_ready(0) || !serial_pack(serial, key) || !memcmp(key, no_serial, 8)) return 0;
    index = memory_find_key(0, key);
    if (index >= SAVED_LIMIT) return 0;
    memory_read(MEMORY_LISTS, MEMORY_FRIEND_NAMES_AT + index * 13u, entry_text, 13);
    return entry_text[0] ? entry_text : 0;
}

#ifdef OUIJA_HOST
static uint8_t list_has(uint8_t l, const char *id) __z88dk_callee
{
    uint8_t key[8];
    return lists_ready[l] && serial_pack(id, key) && memcmp(key, no_serial, 8) &&
           memory_find_key(l, key) < SAVED_LIMIT;
}
#else
/* A ready list has the serial when it packs, is not the free entry and is among its entries. */
static uint8_t list_has(uint8_t l, const char *id) __naked __z88dk_callee
{
    (void)l; (void)id;
    __asm
        pop bc
        dec sp
        pop af                      ; A = list
        pop de                      ; DE = serial text
        push bc
        ld c,a
        ld b,0
        ld hl,_lists_ready
        add hl,bc
        ld a,(hl)
        or a
        ld l,a
        ret z
        ld hl,-8
        add hl,sp
        ld sp,hl                    ; the packed serial
        push bc
        push hl
        push hl
        push de
        call _serial_pack
        ld a,l
        or a
        pop hl
        jr z,lh_no
        push hl
        ld de,_no_serial
        ld b,8
    lh_free:
        ld a,(de)
        cp (hl)
        jr nz,lh_find
        inc de
        inc hl
        djnz lh_free
        pop hl
        jr lh_no
    lh_find:
        pop hl
        pop bc
        push bc
        push hl
        ld a,c
        push af
        inc sp
        call _memory_find_key
        ld a,l
        cp 32
        ld a,0
        adc a,a
        jr lh_out
    lh_no:
        xor a
    lh_out:
        ld hl,10
        add hl,sp
        ld sp,hl
        ld l,a
        ret
    __endasm;
}
#endif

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
uint8_t saved_is_favorite(const char *id) __z88dk_fastcall { return list_has(0, id); }
/* Blocking matches the serial MATCH reports; MATCH does not authenticate it. */
uint8_t saved_is_blocked(const char *id) __z88dk_fastcall { return list_has(1, id); }
