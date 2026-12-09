/* Copyright (C) 2026 M. Ignacio Monge Garcia; GPL-2.0-only. */
#include "contacts.h"
#include "peer_directory.h"
#include "codec.h"
#include "memory.h"
#include <stddef.h>
#include <string.h>

/* Main RAM keeps one byte of facts and one serial hash per slot: what the lobby walk, the
   presence ports and the lookup read on every frame or reply. The serial and the name live in
   the directory region (Memoria); contacts_profile expands one slot into a borrowed copy. */
#define KNOWN 1u
#define ONLINE 2u
#define STATE_SHIFT 2
#define STATE_MASK (3u << STATE_SHIFT)
#define FAVORITE 16u
#define LINKED 128u
#define TRUST_SHIFT 5
#define TRUST_MASK (3u << TRUST_SHIFT)
#define SERIAL_AT(slot) ((uint16_t)(slot) * MEMORY_CONTACT_BYTES)
#define NAME_AT(slot) (SERIAL_AT(slot) + 8u)
OUIJA_STATIC_ASSERT(record_holds_serial_and_name, MEMORY_CONTACT_BYTES == 8u + sizeof(((ContactProfile *)0)->name));
OUIJA_STATIC_ASSERT(state_and_trust_fit, TRUST_BLOCKED <= 3);

static uint8_t facts[MAX_CONTACTS], hashes[MAX_CONTACTS];
/* Nonzero fingerprint of the displayed nick. Only candidates need an SRAM read. */
static uint8_t nick_keys[MAX_CONTACTS];
/* Zero means unused. Start at the serial fingerprint, keep the assigned badge until FORGET. */
static uint8_t badges[MAX_CONTACTS];
static uint8_t order_clean; /* the display order below is current */
static uint8_t names;       /* changes when a name is written: a new contact or a rename */
/* The expanded slot: valid until a call expands another one. */
static ContactProfile shown;
static uint8_t shown_slot = MAX_CONTACTS;
static const ContactProfile no_contact;
static char serial_text_buffer[17];
/* One bit per slot: listed by the lobby reply under way. */
static uint8_t seen[MAX_CONTACTS / 8];
static uint8_t local_state, favorites_only, known_count;

/* A held profile of this slot follows every change to it. */
#ifdef OUIJA_HOST
static void expand(uint8_t slot) __z88dk_fastcall
{
    uint8_t f = facts[slot];
    shown.id = f & KNOWN ? slot + 1 : 0;
    shown.online = (f & ONLINE) != 0;
    shown.state = (f & STATE_MASK) >> STATE_SHIFT;
    shown.favorite = (f & FAVORITE) != 0;
    shown.trust = (f & TRUST_MASK) >> TRUST_SHIFT;
    if (!shown.id) memset(shown.name, 0, sizeof shown.name);
}
#else
/* The cartridge twins of the leaves below test the facts bits and fill the profile by offset. */
OUIJA_STATIC_ASSERT(facts_bits, KNOWN == 1u && ONLINE == 2u && STATE_MASK == 12u && FAVORITE == 16u &&
    TRUST_MASK == 96u && LINKED == 128u && MAX_CONTACTS == 128u && TRUST_REQUEST == 1 && TRUST_BLOCKED == 3 &&
    offsetof(ContactProfile, name) == 2 && offsetof(ContactProfile, online) == 15 &&
    offsetof(ContactProfile, state) == 16 && offsetof(ContactProfile, favorite) == 17 &&
    offsetof(ContactProfile, trust) == 18);
static void expand(uint8_t slot) __naked __z88dk_fastcall
{
    (void)slot;
    __asm
        ld c,l
        ld h,0
        ld de,_facts
        add hl,de
        ld b,(hl)                   ; B = facts, C = slot
        ld hl,_shown
        ld de,0
        bit 0,b
        jr z,ex_id
        ld e,c
        inc de                      ; id = slot + 1
    ex_id:
        ld (hl),e
        inc hl
        ld (hl),d
        inc hl                      ; HL = name
        ld a,d
        or e
        ld a,13
        jr nz,ex_named
    ex_clear:                       ; an unknown slot has no name
        ld (hl),0
        inc hl
        dec a
        jr nz,ex_clear
        jr ex_facts
    ex_named:
        add a,l
        ld l,a
        jr nc,ex_facts
        inc h
    ex_facts:
        ld a,b
        rrca
        and 1
        ld (hl),a                   ; online
        inc hl
        ld a,b
        rrca
        rrca
        and 3
        ld (hl),a                   ; state
        inc hl
        ld a,b
        rrca
        rrca
        rrca
        rrca
        and 1
        ld (hl),a                   ; favorite
        inc hl
        ld a,b
        rlca
        rlca
        rlca
        and 3
        ld (hl),a                   ; trust
        ret
    __endasm;
}
#endif
#ifdef OUIJA_HOST
static void set_facts(uint8_t slot, uint8_t value) __z88dk_callee
{
    if ((facts[slot] ^ value) & (KNOWN | ONLINE | FAVORITE | TRUST_MASK | LINKED)) order_clean = 0;
    facts[slot] = value;
    if (slot == shown_slot) expand(slot);
}
#else
static void set_facts(uint8_t slot, uint8_t value) __naked __z88dk_callee
{
    (void)slot; (void)value;
    __asm
        pop hl
        pop bc                      ; C = slot, B = value
        push hl
        ld h,0
        ld l,c
        ld de,_facts
        add hl,de
        ld a,(hl)
        xor b
        and 0xf3                    ; a change of state alone keeps the order
        jr z,sf_order
        xor a
        ld (_order_clean),a
    sf_order:
        ld (hl),b
        ld a,(_shown_slot)
        cp c
        ret nz
        ld l,c
        jp _expand
    __endasm;
}
#endif

const ContactProfile *contacts_profile(uint8_t slot) __z88dk_fastcall
{
    if (slot >= MAX_CONTACTS) return &no_contact;
    if (slot != shown_slot) {
        shown_slot = slot;
        if (facts[slot] & KNOWN) memory_read(MEMORY_DIRECTORY, NAME_AT(slot), shown.name, sizeof shown.name);
    }
    expand(slot);
    return &shown;
}
/* The facts alone, with no SRAM read: name is not valid, and the next contacts_profile reads it. */
const ContactProfile *contacts_status(uint8_t slot) __z88dk_fastcall
{
    if (slot >= MAX_CONTACTS) return &no_contact;
    if (slot != shown_slot) shown_slot = MAX_CONTACTS;
    expand(slot);
    return &shown;
}
uint8_t contacts_names(void) { return names; }
void contacts_names_changed(void) { ++names; }

static uint8_t nick_key(const char *text) __z88dk_fastcall
{
    uint8_t h = 0;
    for (; *text; ++text) if (*text != ' ') h = (h * 3u) ^ (*text | 32);
    return h ? h : 1;
}

static uint8_t same_nick(const char *a, const char *b)
{
    while (*a && *b) {
        if (*a != *b && ((*a ^ *b) != 32 || (*a | 32) < 'a' || (*a | 32) > 'z')) return 0;
        ++a; ++b;
    }
    while (*a == ' ') ++a;
    while (*b == ' ') ++b;
    return *a == *b;
}

static uint8_t has_twin(uint8_t slot, const char *name) __z88dk_callee
{
    char other[13];
    const uint8_t *p, *end = nick_keys + MAX_CONTACTS;
    if (known_count < 2) return 0;
    for (p = nick_keys; p < end; ++p) {
        p = memchr(p, nick_keys[slot], end - p);
        if (!p) break;
        if (p != nick_keys + slot) {
            memory_read(MEMORY_DIRECTORY, NAME_AT(p - nick_keys), other, sizeof other);
            if (same_nick(name, other)) return 1;
        }
    }
    return 0;
}

const char *contacts_label(uint8_t slot, const char *local) __z88dk_callee
{
    static char label[13];
    static const char hex[] = "0123456789ABCDEF";
    const char *name = contacts_profile(slot)->name;
    uint8_t n, tag;
    if (slot >= MAX_CONTACTS || !*name || (!same_nick(name, local) && !has_twin(slot, name))) return name;
    tag = badges[slot];
    for (n = 0; n < 9 && name[n]; ++n) label[n] = name[n];
    while (n && label[n - 1] == ' ') --n;
    label[n++] = 127;  /* Middle dot in font64, outside the printable MATCH name alphabet. */
    label[n++] = hex[tag >> 4]; label[n++] = hex[tag & 15]; label[n] = 0;
    return label;
}
uint8_t contacts_bits(uint8_t slot) __z88dk_fastcall { return slot < MAX_CONTACTS ? facts[slot] : 0; }
uint8_t contacts_filtered(void) { return favorites_only; }
void contacts_toggle_favorites(void) { favorites_only ^= 1; order_clean = 0; }
uint8_t contacts_local(void) { return local_state; }
uint8_t contacts_count(void) { return known_count; }
uint8_t contacts_online(void)
{
    uint8_t i = MAX_CONTACTS, n = 0;
    do if (facts[--i] & ONLINE) ++n; while (i);
    return n;
}

void contacts_local_state(uint8_t state) __z88dk_fastcall { local_state = state; }

void peer_list_begin(void)
{
    memset(seen, 0, sizeof seen);
}

void contacts_init(void)
{
    memset(facts, 0, sizeof facts);
    memset(nick_keys, 0, sizeof nick_keys);
    memset(badges, 0, sizeof badges);
    peer_list_begin();
    shown_slot = MAX_CONTACTS; ++names;
    local_state = favorites_only = known_count = order_clean = 0;
}

void contacts_offline(void)
{
    uint8_t i;
    for (i = 0; i < MAX_CONTACTS; ++i) facts[i] &= (uint8_t)~(ONLINE | LINKED);
    order_clean = 0;
    if (shown_slot < MAX_CONTACTS) expand(shown_slot);
}

static uint8_t serial_hash(const uint8_t *key) __z88dk_fastcall
{
    uint8_t i, h = 0;
    for (i = 0; i < 8; ++i) h ^= key[i];
    return h;
}

/* The hash rules out almost every row; only a match reads the stored serial. */
static uint8_t find_slot(const uint8_t *key, uint8_t allow_new) __z88dk_callee
{
    uint8_t i, empty = MAX_CONTACTS, h = serial_hash(key), stored[8];
    for (i = 0; i < MAX_CONTACTS; ++i) {
        if (facts[i] & KNOWN) {
            if (hashes[i] != h) continue;
            memory_read(MEMORY_DIRECTORY, SERIAL_AT(i), stored, 8);
            if (!memcmp(stored, key, 8)) return i;
        } else if (empty == MAX_CONTACTS) empty = i;
    }
    return allow_new ? empty : MAX_CONTACTS;
}
uint8_t contacts_find(const char *serial) __z88dk_fastcall
{
    uint8_t key[8];
    return serial_pack(serial, key) ? find_slot(key, 0) : MAX_CONTACTS;
}

uint8_t contacts_peer(const char *serial, const char *name, uint8_t online, uint8_t *changed) __z88dk_callee
{
    uint8_t slot, f;
    struct { uint8_t serial[8]; char name[13]; } record;
    char stored[13];
    *changed = CONTACT_UNCHANGED;
    /* match_api accepts only 16 lowercase hex digits; this guards the stored serial. */
    if (online > 1 || !serial_pack(serial, record.serial)) return MAX_CONTACTS;
    slot = find_slot(record.serial, 1);
    if (slot == MAX_CONTACTS) return slot;
    seen[slot >> 3] |= (uint8_t)(1 << (slot & 7));
    f = facts[slot];
    if (f & KNOWN) memory_read(MEMORY_DIRECTORY, NAME_AT(slot), stored, sizeof stored);
    if (!name || !*name) {
        name = serial;
        if (f & KNOWN) name = stored;
    }
    strncpy(record.name, name, 12);
    record.name[12] = 0;
    if (!(f & KNOWN)) {
        *changed = CONTACT_ADDED;
        memory_write(MEMORY_DIRECTORY, SERIAL_AT(slot), &record, sizeof record);
        hashes[slot] = serial_hash(record.serial);
        {
            uint8_t tag = hashes[slot];
            while (!tag || memchr(badges, tag, sizeof badges)) ++tag;
            badges[slot] = tag;
        }
        ++known_count; ++names;   /* a row may still show this slot's previous contact */
        f = KNOWN;
    } else {
        if (strcmp(stored, record.name)) {
            *changed = CONTACT_RENAMED;
            memory_write(MEMORY_DIRECTORY, NAME_AT(slot), record.name, sizeof record.name);
            ++names;
        } else {
            if (((f & ONLINE) != 0) == online) return slot;
            *changed = CONTACT_PRESENCE_CHANGED;
        }
    }
    if (*changed >= CONTACT_ADDED) nick_keys[slot] = nick_key(record.name);
    if (slot == shown_slot) memcpy(shown.name, record.name, sizeof record.name);
    set_facts(slot, online ? f | ONLINE : f & (uint8_t)~(ONLINE | LINKED));
    return slot;
}

#ifdef OUIJA_HOST
uint8_t contacts_state(uint8_t slot, uint8_t state, uint8_t online) __z88dk_callee
{
    uint8_t f, next;
    if (slot >= MAX_CONTACTS || state > 2 || online > 1) return 0;
    f = facts[slot];
    if (!(f & KNOWN)) return 0;
    next = (uint8_t)((f & (uint8_t)~(STATE_MASK | ONLINE)) | (state << STATE_SHIFT) | (online ? ONLINE : 0));
    if (!online) next &= (uint8_t)~LINKED;
    if (next == f) return 0;
    set_facts(slot, next);
    return 1;
}
#else
uint8_t contacts_state(uint8_t slot, uint8_t state, uint8_t online) __naked __z88dk_callee
{
    (void)slot; (void)state; (void)online;
    __asm
        pop hl
        pop bc                      ; C = slot, B = state
        dec sp
        pop af                      ; A = online
        push hl
        cp 2
        jr nc,cs_no
        add a,a
        ld d,a                      ; D = the ONLINE bit
        ld a,b
        cp 3
        jr nc,cs_no
        add a,a
        add a,a
        or d
        ld d,a                      ; D = the state and ONLINE bits
        bit 7,c
        jr nz,cs_no
        ld hl,_facts
        ld b,0
        add hl,bc
        ld a,(hl)
        ld e,a                      ; E = facts as they are
        rrca
        jr nc,cs_no
        ld a,e
        and 0xf1
        or d
        bit 1,d
        jr nz,cs_next
        and 0x7f                    ; offline drops the link
    cs_next:
        cp e
        jr z,cs_no
        ld b,a
        push bc
        call _set_facts
        ld l,1
        ret
    cs_no:
        ld l,0
        ret
    __endasm;
}
#endif

static uint8_t trust_of(uint8_t slot) __z88dk_fastcall { return (facts[slot] & TRUST_MASK) >> TRUST_SHIFT; }
#ifdef OUIJA_HOST
static void set_trust(uint8_t slot, uint8_t trust) __z88dk_callee
{
    set_facts(slot, (uint8_t)((facts[slot] & (uint8_t)~TRUST_MASK) | (trust << TRUST_SHIFT)));
}
#else
static void set_trust(uint8_t slot, uint8_t trust) __naked __z88dk_callee
{
    (void)slot; (void)trust;
    __asm
        pop hl
        pop bc                      ; C = slot, B = trust
        push hl
        ld a,b
        rrca
        rrca
        rrca
        ld d,a                      ; trust at its two bits
        ld hl,_facts
        ld b,0
        add hl,bc
        ld a,(hl)
        and 0x9f
        or d
    st_store:                       ; facts of slot C take A
        ld b,a
        push bc
        call _set_facts
        ret
    __endasm;
}
#endif
static uint8_t favorite_of(uint8_t slot) __z88dk_fastcall { return (facts[slot] & FAVORITE) != 0; }
#ifdef OUIJA_HOST
static void set_favorite(uint8_t slot, uint8_t value) __z88dk_callee
{
    set_facts(slot, value ? facts[slot] | FAVORITE : facts[slot] & (uint8_t)~FAVORITE);
}
#else
static void set_favorite(uint8_t slot, uint8_t value) __naked __z88dk_callee
{
    (void)slot; (void)value;
    __asm
        pop hl
        pop bc                      ; C = slot, B = value
        push hl
        ld d,b
        ld hl,_facts
        ld b,0
        add hl,bc
        ld a,(hl)
        and 0xef
        inc d
        dec d
        jr z,st_store
        or 0x10
        jr st_store
    __endasm;
}
#endif

void contacts_request(uint8_t slot) __z88dk_fastcall { set_trust(slot, TRUST_REQUEST); }
uint8_t contacts_asking(uint8_t slot) __z88dk_fastcall
{
    return slot < MAX_CONTACTS && trust_of(slot) == TRUST_REQUEST;
}
uint8_t contacts_expire(uint8_t slot) __z88dk_fastcall
{
    if (!contacts_asking(slot)) return 0;
    set_trust(slot, TRUST_NONE);
    return 1;
}
uint8_t contacts_linked(uint8_t slot) __z88dk_fastcall
{
    if (trust_of(slot) != TRUST_NONE) return 0;
    set_trust(slot, TRUST_ACCEPTED);
    return 1;
}
void contacts_answer(uint8_t slot, uint8_t accept) __z88dk_callee
{
    set_trust(slot, accept ? TRUST_ACCEPTED : TRUST_NONE);
}

void contacts_restore(uint8_t slot, uint8_t favorite, uint8_t blocked) __z88dk_callee
{
    uint8_t trust = trust_of(slot);
    if (blocked) contacts_set_linked(slot, 0);
    set_favorite(slot, favorite);
    if (blocked) set_trust(slot, TRUST_BLOCKED);
    else if (trust == TRUST_BLOCKED || favorite) set_trust(slot, favorite ? TRUST_ACCEPTED : TRUST_NONE);
}

void contacts_favorite(uint8_t slot, uint8_t value) __z88dk_callee
{
    set_favorite(slot, value);
    if (value && trust_of(slot) != TRUST_BLOCKED) set_trust(slot, TRUST_ACCEPTED);
}

void contacts_block(uint8_t slot, uint8_t value) __z88dk_callee
{
    if (value) contacts_set_linked(slot, 0);
    set_trust(slot, value ? TRUST_BLOCKED : favorite_of(slot) ? TRUST_ACCEPTED : TRUST_NONE);
}
#ifdef OUIJA_HOST
uint8_t contacts_set_linked(uint8_t slot, uint8_t on) __z88dk_callee
{
    uint8_t f, next;
    if (slot >= MAX_CONTACTS || !((f = facts[slot]) & KNOWN)) return 0;
    next = on && (f & ONLINE) && trust_of(slot) != TRUST_BLOCKED ? f | LINKED : f & (uint8_t)~LINKED;
    if (f == next) return 0;
    set_facts(slot, next);
    return 1;
}
#else
uint8_t contacts_set_linked(uint8_t slot, uint8_t on) __naked __z88dk_callee
{
    (void)slot; (void)on;
    __asm
        pop hl
        pop bc                      ; C = slot, B = on
        push hl
        bit 7,c
        jr nz,sl_no
        ld d,b
        ld hl,_facts
        ld b,0
        add hl,bc
        ld a,(hl)
        ld e,a                      ; E = facts as they are
        rrca
        jr nc,sl_no
        ld a,e
        and 0x7f
        ld b,a                      ; B = facts without the link
        inc d
        dec d
        jr z,sl_next
        bit 1,e
        jr z,sl_next                ; offline
        ld a,e
        and 0x60
        cp 0x60
        jr z,sl_next                ; blocked
        set 7,b
    sl_next:
        ld a,b
        cp e
        jr z,sl_no
        push bc
        call _set_facts
        ld l,1
        ret
    sl_no:
        ld l,0
        ret
    __endasm;
}
#endif

void contacts_saved_removed(uint8_t slot, uint8_t list) __z88dk_callee
{
    if (list == 1) set_favorite(slot, 0);
    else set_trust(slot, favorite_of(slot) ? TRUST_ACCEPTED : TRUST_NONE);
}

void contacts_forget(uint8_t slot) __z88dk_fastcall
{
    if (facts[slot] & KNOWN) { --known_count; ++names; nick_keys[slot] = badges[slot] = 0; }
    set_facts(slot, 0);
    (void)contacts_missed(slot);
}

#ifdef OUIJA_HOST
uint8_t contacts_missed(uint8_t slot) __z88dk_fastcall
{
    uint8_t *b = seen + (slot >> 3), m = (uint8_t)(1 << (slot & 7)), missed = !(*b & m);
    *b &= (uint8_t)~m;
    return missed;
}
#else
uint8_t contacts_missed(uint8_t slot) __naked __z88dk_fastcall
{
    (void)slot;
    __asm
        ld a,l
        and 7
        ld b,a
        inc b
        xor a
        scf
    cm_bit:
        rla
        djnz cm_bit
        ld c,a                      ; C = the bit of the slot
        ld a,l
        rrca
        rrca
        rrca
        and 0x1f
        ld e,a
        ld d,b
        ld hl,_seen
        add hl,de
        ld a,(hl)
        and c
        ld e,l
        ld l,1
        ret z                       ; not seen: missed
        ld l,e
        xor (hl)
        ld (hl),a
        ld l,0
        ret
    __endasm;
}
#endif

uint8_t contacts_next_missed(uint8_t slot) __z88dk_fastcall
{
    for (; slot < MAX_CONTACTS; ++slot)
        if ((facts[slot] & KNOWN) && contacts_missed(slot)) return slot;
    return MAX_CONTACTS;
}

#ifdef OUIJA_HOST
uint8_t contact_listed(uint8_t slot) __z88dk_fastcall
{
    uint8_t f = facts[slot];
    /* A requester stays listed under FAVS: Y/N answer on its row. */
    return (f & KNOWN) && (!favorites_only || (f & FAVORITE) || (f & TRUST_MASK) == (TRUST_REQUEST << TRUST_SHIFT));
}
#else
uint8_t contact_listed(uint8_t slot) __naked __z88dk_fastcall
{
    (void)slot;
    __asm
        ld h,0
        ld de,_facts
        add hl,de
        ld e,(hl)
        ld l,0
        bit 0,e
        ret z
        inc l
        ld a,(_favorites_only)
        or a
        ret z
        bit 4,e
        ret nz
        ld a,e
        and 0x60
        cp 0x20                     ; a requester stays listed under FAVS
        ret z
        dec l
        ret
    __endasm;
}
#endif

/* Pending requests, confirmed links, favourites, lobby, blocked. The favourite and lobby
   groups put online first; slot order within each state. 255 starts the contact walk,
   MAX_CONTACTS ends it. */
#ifdef OUIJA_HOST
static uint8_t group(uint8_t slot) __z88dk_fastcall
{
    uint8_t f = facts[slot];
    if ((f & TRUST_MASK) == TRUST_MASK) return 6;
    if ((f & TRUST_MASK) == (TRUST_REQUEST << TRUST_SHIFT)) return 0;
    if (f & LINKED) return 1;
    return (uint8_t)((f & FAVORITE ? 2 : 4) + !(f & ONLINE));
}
#else
static uint8_t group(uint8_t slot) __naked __z88dk_fastcall
{
    (void)slot;
    __asm
        ld h,0
        ld de,_facts
        add hl,de
        ld e,(hl)
        ld a,e
        and 0x60
        ld l,6
        cp 0x60
        ret z
        ld l,0
        cp 0x20
        ret z
        inc l
        bit 7,e
        ret nz
        ld l,2
        bit 4,e
        jr nz,gr_online
        ld l,4
    gr_online:
        bit 1,e
        ret nz
        inc l
        ret
    __endasm;
}
#endif
/* The display order is cached: draw_lobby walks it once per row and once per listed contact,
   so a cursor move must not rescan the directory for each step. Any change to facts or to the
   favourites filter invalidates the order. The cartridge counts seven buckets and fills them
   in two passes over the directory. */
#define UNLISTED 255u
OUIJA_STATIC_ASSERT(order_fits_cpir, MAX_CONTACTS + LOBBY_GROUPS <= 255);
static uint8_t order[MAX_CONTACTS + LOBBY_GROUPS], order_count;
#ifndef OUIJA_HOST
static uint8_t order_buckets[7];
#endif
#ifdef OUIJA_HOST
static void order_build(void)
{
    uint8_t g, i, n = 0, last = 255, header;
    for (g = 0; g < 7; ++g)
        for (i = 0; i < MAX_CONTACTS; ++i)
            if (contact_listed(i) && group(i) == g) {
                header = g ? LOBBY_CONNECTED + g / 2u : LOBBY_REQUESTS;
                if (header != last) order[n++] = last = header;
                order[n++] = i;
            }
    order_count = n; order_clean = 1;
}
#else
/* Count seven buckets, then place each contact once. Each online/offline pair shares its heading.
   No SRAM access is needed to rebuild or navigate. Facts bits are asserted below. */
OUIJA_STATIC_ASSERT(order_bits, KNOWN == 1u && ONLINE == 2u && FAVORITE == 16u && MAX_CONTACTS == 128u &&
    TRUST_MASK == 96u && TRUST_REQUEST == 1 && TRUST_BLOCKED == 3 && LOBBY_REQUESTS == 132u);
static void order_build(void) __naked
{
    __asm
        ld hl, _order_buckets
        ld de, _order_buckets + 1
        ld bc, 6
        ld (hl), 0
        ldir
        ld d, 0                 ; count first, then place each contact
    ob_restart:
        ld b, 1
        ld a, (_favorites_only)
        or a
        jr z, ob_filter
        ld b, 17
    ob_filter:
        ld hl, _facts
        ld e, 0
    ob_loop:
        ld a, (hl)
        and b
        cp b
        jr z, ob_listed
        ld a, (hl)
        and 97                  ; KNOWN | trust
        cp 33                   ; a known requester passes FAVS
        jr nz, ob_next
    ob_listed:
        call ob_classify
        push hl
        ld hl, _order_buckets
        add a, l
        ld l, a
        jr nc, ob_bucket
        inc h
    ob_bucket:
        ld a, d
        or a
        jr nz, ob_place
        inc (hl)
        jr ob_restore
    ob_place:
        ld c, (hl)
        inc (hl)                ; next visual rank in this bucket
        ld hl, _order
        ld a, l
        add a, c
        ld l, a
        jr nc, ob_order
        inc h
    ob_order:
        ld (hl), e
    ob_restore:
        pop hl
    ob_next:
        inc hl
        inc e
        bit 7, e
        jr z, ob_loop
        ld a, d
        or a
        jr nz, ob_done
        ; Counts become starts, with one heading before each nonempty group.
        ld hl, _order_buckets
        ld b, 255               ; last heading
        ld d, 0                 ; bucket
        ld e, 0                 ; visual rank
    ob_prefix:
        ld c, (hl)
        ld a, c
        or a
        jr z, ob_empty
        ld a, d
        or a
        ld a, 132               ; bucket 0: REQUESTS
        jr z, ob_heading
        ld a, d
        srl a
        add a, 128              ; buckets 1..6: 128 + bucket / 2
    ob_heading:
        cp b
        jr z, ob_same_heading
        ld b, a
        push hl
        push de
        ld d, 0
        ld hl, _order
        add hl, de
        pop de
        ld (hl), a
        pop hl
        inc e
    ob_same_heading:
        ld (hl), e
        ld a, e
        add a, c
        ld e, a
    ob_empty:
        inc hl
        inc d
        ld a, d
        cp 7
        jr nz, ob_prefix
        ld a, e
        ld (_order_count), a
        ld d, 1
        jp ob_restart            ; beyond JR range
    ob_done:
        ld a, 1
        ld (_order_clean), a
        ret
    ob_classify:
        ld a, (hl)
        and 96
        sub 32
        ret z                   ; request: bucket 0
        cp 64
        ld a, 6
        ret z                   ; blocked
        bit 7, (hl)
        ld a, 1
        ret nz
        bit 4, (hl)
        ld a, 2
        jr nz, ob_presence
        ld a, 4
    ob_presence:
        bit 1, (hl)
        ret nz
        inc a
        ret
    __endasm;
}
#endif
/* Each rebuild is a new order: the renderer compares this to know the list moved. */
static uint8_t order_epoch;
static void order_ready(void)
{
    if (order_clean) return;
    order_build();
    ++order_epoch;
}
uint8_t contact_order(void) { order_ready(); return order_epoch; }
static uint16_t rank(uint8_t slot) __z88dk_fastcall { return (uint16_t)group(slot) << 8 | slot; }
#ifdef OUIJA_HOST
static uint8_t find_order(uint8_t slot) __z88dk_fastcall
{
    const uint8_t *p = order_count ? memchr(order, slot, order_count) : 0;
    return p ? (uint8_t)(p - order) : UNLISTED;
}
#else
static uint8_t find_order(uint8_t slot) __naked __z88dk_fastcall
{
    (void)slot;
    __asm
        ld a, (_order_count)
        or a
        jr z, fo_none
        ld c, a
        ld b, 0
        ld a, l
        ld hl, _order
        cpir
        jr nz, fo_none
        dec hl
        ld de, _order
        or a
        sbc hl, de
        ret
    fo_none:
        ld l, 255
        ret
    __endasm;
}
#endif
/* Insertion index when an unlisted slot is stepped past. */
static uint8_t insert_at(uint8_t slot) __z88dk_fastcall
{
    uint8_t p;
    for (p = 0; p < order_count; ++p)
        if (order[p] < MAX_CONTACTS && rank(order[p]) >= rank(slot)) break;
    return p;
}
uint8_t contact_next(uint8_t slot) __z88dk_fastcall
{
    uint8_t p;
    order_ready();
    if (slot >= MAX_CONTACTS) p = 0;
    else if ((p = find_order(slot)) != UNLISTED) ++p;
    else p = insert_at(slot);
    if (p < order_count && order[p] >= MAX_CONTACTS) ++p;
    return p < order_count ? order[p] : MAX_CONTACTS;
}
uint8_t contact_total(void) { order_ready(); return order_count; }
uint8_t contact_rank(uint8_t slot) __z88dk_fastcall
{
    if (slot >= MAX_CONTACTS) return UNLISTED;
    order_ready();
    return find_order(slot);
}
uint8_t contact_at(uint8_t rank) __z88dk_fastcall
{
    order_ready();
    return rank < order_count ? order[rank] : VIEW_LOBBY;
}
uint8_t contact_prev(uint8_t slot) __z88dk_fastcall
{
    uint8_t p;
    order_ready();
    if (slot >= MAX_CONTACTS) p = order_count;
    else if ((p = find_order(slot)) == UNLISTED) p = insert_at(slot);
    if (p && order[p - 1] >= MAX_CONTACTS) --p;
    return p ? order[p - 1] : MAX_CONTACTS;
}

/* Borrowed until the next call. */
const char *peer_serial(uint8_t slot) __z88dk_fastcall
{
    uint8_t bytes[8];
    if (slot >= MAX_CONTACTS || !(facts[slot] & KNOWN)) return "";
    memory_read(MEMORY_DIRECTORY, SERIAL_AT(slot), bytes, 8);
    serial_text(bytes, serial_text_buffer);
    return serial_text_buffer;
}
uint8_t peer_state(uint8_t slot) __z88dk_fastcall { return (facts[slot] & STATE_MASK) >> STATE_SHIFT; }

uint8_t peer_presence(uint8_t slot) __z88dk_fastcall
{
    uint8_t f = facts[slot];
    return (f & KNOWN ? PEER_KNOWN : 0) | (f & ONLINE ? PEER_ONLINE : 0) | (f & FAVORITE) |
           (trust_of(slot) == TRUST_ACCEPTED ? PEER_ACCEPTED : 0);
}
OUIJA_STATIC_ASSERT(peer_favorite_bit, PEER_FAVORITE == FAVORITE);
