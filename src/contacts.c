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
#define TRUST_SHIFT 5
#define TRUST_MASK (3u << TRUST_SHIFT)
#define SERIAL_AT(slot) ((uint16_t)(slot) * MEMORY_CONTACT_BYTES)
#define NAME_AT(slot) (SERIAL_AT(slot) + 8u)
OUIJA_STATIC_ASSERT(record_holds_serial_and_name, MEMORY_CONTACT_BYTES == 8u + sizeof(((ContactProfile *)0)->name));
OUIJA_STATIC_ASSERT(state_and_trust_fit, TRUST_BLOCKED <= 3);

static uint8_t facts[MAX_CONTACTS], hashes[MAX_CONTACTS];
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
static void set_facts(uint8_t slot, uint8_t value) __z88dk_callee
{
    /* Only listing, presence and favourite move a row: a state or trust change keeps the order. */
    if ((facts[slot] ^ value) & (KNOWN | ONLINE | FAVORITE)) order_clean = 0;
    facts[slot] = value;
    if (slot == shown_slot) expand(slot);
}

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
uint8_t contacts_bits(uint8_t slot) __z88dk_fastcall { return slot < MAX_CONTACTS ? facts[slot] : 0; }
uint8_t contacts_filtered(void) { return favorites_only; }
void contacts_toggle_favorites(void) { favorites_only ^= 1; order_clean = 0; }
uint8_t contacts_local(void) { return local_state; }
uint8_t contacts_count(void) { return known_count; }

void contacts_local_state(uint8_t state) __z88dk_fastcall { local_state = state; }

void peer_list_begin(void)
{
    memset(seen, 0, sizeof seen);
}

void contacts_init(void)
{
    memset(facts, 0, sizeof facts);
    peer_list_begin();
    shown_slot = MAX_CONTACTS; ++names;
    local_state = favorites_only = known_count = order_clean = 0;
}

void contacts_offline(void)
{
    uint8_t i;
    for (i = 0; i < MAX_CONTACTS; ++i) facts[i] &= (uint8_t)~ONLINE;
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
    name = name && *name ? name : serial;
    strncpy(record.name, name, 12);
    record.name[12] = 0;
    f = facts[slot];
    if (!(f & KNOWN)) {
        *changed = CONTACT_ADDED;
        memory_write(MEMORY_DIRECTORY, SERIAL_AT(slot), &record, sizeof record);
        hashes[slot] = serial_hash(record.serial);
        ++known_count; ++names;   /* a row may still show this slot's previous contact */
        f = KNOWN;
    } else {
        memory_read(MEMORY_DIRECTORY, NAME_AT(slot), stored, sizeof stored);
        if (strcmp(stored, record.name)) {
            *changed = CONTACT_RENAMED;
            memory_write(MEMORY_DIRECTORY, NAME_AT(slot), record.name, sizeof record.name);
            ++names;
        } else {
            if (((f & ONLINE) != 0) == online) return slot;
            *changed = CONTACT_PRESENCE_CHANGED;
        }
    }
    if (slot == shown_slot) memcpy(shown.name, record.name, sizeof record.name);
    set_facts(slot, online ? f | ONLINE : f & (uint8_t)~ONLINE);
    return slot;
}

uint8_t contacts_state(uint8_t slot, uint8_t state, uint8_t online) __z88dk_callee
{
    uint8_t f, next;
    if (slot >= MAX_CONTACTS || state > 2 || online > 1) return 0;
    f = facts[slot];
    if (!(f & KNOWN)) return 0;
    next = (uint8_t)((f & (uint8_t)~(STATE_MASK | ONLINE)) | (state << STATE_SHIFT) | (online ? ONLINE : 0));
    if (next == f) return 0;
    set_facts(slot, next);
    return 1;
}

static uint8_t trust_of(uint8_t slot) __z88dk_fastcall { return (facts[slot] & TRUST_MASK) >> TRUST_SHIFT; }
static void set_trust(uint8_t slot, uint8_t trust) __z88dk_callee
{
    set_facts(slot, (uint8_t)((facts[slot] & (uint8_t)~TRUST_MASK) | (trust << TRUST_SHIFT)));
}
static uint8_t favorite_of(uint8_t slot) __z88dk_fastcall { return (facts[slot] & FAVORITE) != 0; }
static void set_favorite(uint8_t slot, uint8_t value) __z88dk_callee
{
    set_facts(slot, value ? facts[slot] | FAVORITE : facts[slot] & (uint8_t)~FAVORITE);
}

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
    set_trust(slot, value ? TRUST_BLOCKED : favorite_of(slot) ? TRUST_ACCEPTED : TRUST_NONE);
}

void contacts_saved_removed(uint8_t slot, uint8_t list) __z88dk_callee
{
    if (list == 1) set_favorite(slot, 0);
    else set_trust(slot, favorite_of(slot) ? TRUST_ACCEPTED : TRUST_NONE);
}

void contacts_forget(uint8_t slot) __z88dk_fastcall
{
    if (facts[slot] & KNOWN) --known_count;
    set_facts(slot, 0);
    (void)contacts_missed(slot);
}

uint8_t contacts_missed(uint8_t slot) __z88dk_fastcall
{
    uint8_t *b = seen + (slot >> 3), m = (uint8_t)(1 << (slot & 7)), missed = !(*b & m);
    *b &= (uint8_t)~m;
    return missed;
}

uint8_t contacts_next_missed(uint8_t slot) __z88dk_fastcall
{
    for (; slot < MAX_CONTACTS; ++slot)
        if ((facts[slot] & KNOWN) && contacts_missed(slot)) return slot;
    return MAX_CONTACTS;
}

uint8_t contact_listed(uint8_t slot) __z88dk_fastcall
{
    uint8_t f = facts[slot];
    return (f & KNOWN) && (!favorites_only || (f & FAVORITE));
}

/* Display order: online favourites, other online rows, then offline rows; slot order within
   each. 255 starts the walk and MAX_CONTACTS ends it. */
static uint8_t group(uint8_t slot) __z88dk_fastcall
{
    uint8_t f = facts[slot];
    return f & ONLINE ? !(f & FAVORITE) : 2;
}
/* The display order is cached: draw_lobby walks it once per row and once per listed contact,
   so a cursor move must not rescan the directory for each step. Any change to facts or to the
   favourites filter clears order_clean; the next walk rebuilds it in two passes. */
#define UNLISTED 255u
static uint8_t order[MAX_CONTACTS], position[MAX_CONTACTS], order_count;
#ifdef OUIJA_HOST
static void order_build(void)
{
    uint8_t g, i, n = 0;
    memset(position, UNLISTED, sizeof position);
    for (g = 0; g < 3; ++g)
        for (i = 0; i < MAX_CONTACTS; ++i)
            if (contact_listed(i) && group(i) == g) { position[i] = n; order[n++] = i; }
    order_count = n; order_clean = 1;
}
#else
/* The same three passes in Z80: an arrival or a departure rebuilds the order in the frame that
   draws it, and SDCC's version took about 70k T, a whole frame. This one takes about 25k T.
   Facts bits: KNOWN 1, ONLINE 2, FAVORITE 16 (asserted below). */
OUIJA_STATIC_ASSERT(order_bits, KNOWN == 1u && ONLINE == 2u && FAVORITE == 16u && MAX_CONTACTS == 128u);
static void order_build(void) __naked
{
    __asm
        ld hl, _position
        ld de, _position + 1
        ld bc, 127
        ld (hl), 255
        ldir
        ld b, 0x01              ; need KNOWN
        ld a, (_favorites_only)
        or a
        jr z, ob_need
        ld b, 0x11              ; need KNOWN and FAVORITE
    ob_need:
        ld c, 0                 ; rows laid out so far
        ld d, 0                 ; group of this pass
    ob_pass:
        ld hl, _facts
        ld e, 0                 ; slot
    ob_loop:
        ld a, (hl)
        and b
        cp b
        jr nz, ob_next
        ld a, (hl)
        bit 1, a                ; ONLINE
        jr z, ob_offline
        and 0x10                ; FAVORITE
        ld a, 0
        jr nz, ob_group
        inc a
        jr ob_group
    ob_offline:
        ld a, 2
    ob_group:
        cp d
        jr nz, ob_next
        push hl
        ld hl, _position        ; position[slot] = rank
        ld a, l
        add a, e
        ld l, a
        jr nc, ob_p
        inc h
    ob_p:
        ld (hl), c
        ld hl, _order           ; order[rank] = slot
        ld a, l
        add a, c
        ld l, a
        jr nc, ob_o
        inc h
    ob_o:
        ld (hl), e
        pop hl
        inc c
    ob_next:
        inc hl
        inc e
        bit 7, e                ; 128 slots
        jr z, ob_loop
        inc d
        ld a, d
        cp 3
        jr nz, ob_pass
        ld a, c
        ld (_order_count), a
        ld a, 1
        ld (_order_clean), a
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
/* Where slot sits in the order: its own place if listed, else the count of rows before it. */
static uint8_t place(uint8_t slot) __z88dk_fastcall
{
    uint8_t p;
    order_ready();
    if ((p = position[slot]) != UNLISTED) return p;
    for (p = 0; p < order_count && rank(order[p]) < rank(slot); ++p) {}
    return p;
}
uint8_t contact_next(uint8_t slot) __z88dk_fastcall
{
    uint8_t p;
    if (slot >= MAX_CONTACTS) { order_ready(); p = 0; }
    else { p = place(slot); if (position[slot] != UNLISTED) ++p; }
    return p < order_count ? order[p] : MAX_CONTACTS;
}
uint8_t contact_total(void) { order_ready(); return order_count; }
uint8_t contact_rank(uint8_t slot) __z88dk_fastcall
{
    if (slot >= MAX_CONTACTS) return UNLISTED;
    order_ready();
    return position[slot];
}
uint8_t contact_at(uint8_t rank) __z88dk_fastcall
{
    order_ready();
    return rank < order_count ? order[rank] : MAX_CONTACTS;
}
uint8_t contact_prev(uint8_t slot) __z88dk_fastcall
{
    uint8_t p;
    if (slot >= MAX_CONTACTS) { order_ready(); p = order_count; }
    else p = place(slot);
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
    return (f & KNOWN ? PEER_KNOWN : 0) | (f & ONLINE ? PEER_ONLINE : 0) |
           (trust_of(slot) == TRUST_ACCEPTED ? PEER_ACCEPTED : 0);
}
