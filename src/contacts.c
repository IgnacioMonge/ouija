/* Copyright (C) 2026 M. Ignacio Monge Garcia; GPL-2.0-only. */
#include "contacts.h"
#include "peer_directory.h"
#include "codec.h"
#include <stddef.h>
#include <string.h>

/* The serial is kept as its 8 bytes: 64 rows save 576 B over the hex text. */
typedef struct {
    ContactProfile peer;
    uint8_t serial[8];
} ContactEntry;

OUIJA_STATIC_ASSERT(peer_at_zero, offsetof(ContactEntry, peer) == 0);
#ifndef OUIJA_HOST
OUIJA_STATIC_ASSERT(contact_entry_size, sizeof(ContactEntry) == 27u);
#endif

static ContactEntry contacts[MAX_CONTACTS];
static char serial_text[17];
/* One bit per slot: listed by the lobby reply under way. */
static uint8_t seen[MAX_CONTACTS / 8];
static uint8_t local_state, favorites_only;
/* One call per site: SDCC otherwise expands the 36-byte index multiply at each of them. */
static ContactEntry *entry_at(uint8_t slot) __z88dk_fastcall { return contacts + slot; }
const ContactProfile *contacts_profile(uint8_t slot) __z88dk_fastcall { return &entry_at(slot)->peer; }
uint8_t contacts_filtered(void) { return favorites_only; }
void contacts_toggle_favorites(void) { favorites_only ^= 1; }
uint8_t contacts_local(void) { return local_state; }

void contacts_local_state(uint8_t state) __z88dk_fastcall { local_state = state; }

void contacts_init(void)
{
    uint8_t i;
    for (i = 0; i < MAX_CONTACTS; ++i) contacts_forget(i);
    local_state = favorites_only = 0;
}

void contacts_offline(void)
{
    uint8_t i;
    for (i = 0; i < MAX_CONTACTS; ++i) entry_at(i)->peer.online = 0;
}

/* 16 lowercase hex digits into 8 bytes; 0 for anything else. */
static uint8_t pack(const char *serial, uint8_t *out) __z88dk_callee
{
    uint8_t i, hi, lo;
    if (!serial) return 0;
    for (i = 0; i < 8; ++i, serial += 2) {
        hi = hex_value((uint8_t)serial[0]); lo = hex_value((uint8_t)serial[1]);
        if (hi > 15 || lo > 15 || (uint8_t)(serial[0] - 'A') < 6 || (uint8_t)(serial[1] - 'A') < 6) return 0;
        out[i] = (uint8_t)(hi << 4 | lo);
    }
    return !*serial;
}

static uint8_t find_slot(const uint8_t *key, uint8_t allow_new) __z88dk_callee
{
    uint8_t i, empty = MAX_CONTACTS;
    const ContactEntry *c = contacts;
    for (i = 0; i < MAX_CONTACTS; ++i, ++c) {
        if (c->peer.id) {
            if (!memcmp(c->serial, key, 8)) return i;
        } else if (empty == MAX_CONTACTS) empty = i;
    }
    return allow_new ? empty : MAX_CONTACTS;
}
uint8_t contacts_find(const char *serial) __z88dk_fastcall
{
    uint8_t key[8];
    return pack(serial, key) ? find_slot(key, 0) : MAX_CONTACTS;
}

uint8_t contacts_peer(const char *serial, const char *name, uint8_t online, uint8_t *changed) __z88dk_callee
{
    uint8_t slot, key[8];
    ContactEntry *c;
    char clean[13];
    *changed = 0;
    /* match_api accepts only 16 lowercase hex digits; this guards ContactEntry.serial. */
    if (online > 1 || !pack(serial, key)) return MAX_CONTACTS;
    slot = find_slot(key, 1);
    if (slot == MAX_CONTACTS) return slot;
    seen[slot >> 3] |= (uint8_t)(1 << (slot & 7));
    c = entry_at(slot);
    name = name && *name ? name : serial;
    strncpy(clean, name, 12);
    clean[12] = 0;
    if (!c->peer.id) {
        *changed = 2;
        c->peer.id = slot + 1;
        memcpy(c->serial, key, 8);
    } else {
        if (!strcmp(c->peer.name, clean) && c->peer.online == online) return slot;
        *changed = 1;
    }
    strcpy(c->peer.name, clean);
    c->peer.online = online;
    return slot;
}

uint8_t contacts_state(uint8_t slot, uint8_t state, uint8_t online) __z88dk_callee
{
    ContactEntry *c;
    if (slot >= MAX_CONTACTS || state > 2 || online > 1) return 0;
    c = entry_at(slot);
    if (!c->peer.id) return 0;
    if (c->peer.state == state && c->peer.online == online) return 0;
    c->peer.state = state;
    c->peer.online = online;
    return 1;
}

static uint8_t *trust_at(uint8_t slot) __z88dk_fastcall { return &entry_at(slot)->peer.trust; }

void contacts_request(uint8_t slot) __z88dk_fastcall { *trust_at(slot) = TRUST_REQUEST; }
uint8_t contacts_asking(uint8_t slot) __z88dk_fastcall
{
    return slot < MAX_CONTACTS && *trust_at(slot) == TRUST_REQUEST;
}
uint8_t contacts_expire(uint8_t slot) __z88dk_fastcall
{
    if (!contacts_asking(slot)) return 0;
    *trust_at(slot) = TRUST_NONE;
    return 1;
}
uint8_t contacts_linked(uint8_t slot) __z88dk_fastcall
{
    uint8_t *t = trust_at(slot);
    if (*t != TRUST_NONE) return 0;
    *t = TRUST_ACCEPTED;
    return 1;
}
void contacts_answer(uint8_t slot, uint8_t accept) __z88dk_callee
{
    *trust_at(slot) = accept ? TRUST_ACCEPTED : TRUST_NONE;
}

void contacts_restore(uint8_t slot, uint8_t favorite, uint8_t blocked) __z88dk_callee
{
    ContactProfile *c = &entry_at(slot)->peer;
    c->favorite = favorite;
    if (blocked) c->trust = TRUST_BLOCKED;
    else if (c->trust == TRUST_BLOCKED || favorite) c->trust = favorite ? TRUST_ACCEPTED : TRUST_NONE;
}

void contacts_favorite(uint8_t slot, uint8_t value) __z88dk_callee
{
    ContactProfile *c = &entry_at(slot)->peer;
    c->favorite = value;
    if (value && c->trust != TRUST_BLOCKED) c->trust = TRUST_ACCEPTED;
}

void contacts_block(uint8_t slot, uint8_t value) __z88dk_callee
{
    ContactProfile *c = &entry_at(slot)->peer;
    c->trust = value ? TRUST_BLOCKED : c->favorite ? TRUST_ACCEPTED : TRUST_NONE;
}

void contacts_saved_removed(uint8_t slot, uint8_t list) __z88dk_callee
{
    ContactProfile *c = &entry_at(slot)->peer;
    if (list == 1) c->favorite = 0;
    else c->trust = c->favorite ? TRUST_ACCEPTED : TRUST_NONE;
}

void contacts_forget(uint8_t slot) __z88dk_fastcall
{
    memset(entry_at(slot), 0, sizeof(ContactEntry));
    (void)contacts_missed(slot);
}

uint8_t contacts_missed(uint8_t slot) __z88dk_fastcall
{
    uint8_t *b = seen + (slot >> 3), m = (uint8_t)(1 << (slot & 7)), missed = !(*b & m);
    *b &= (uint8_t)~m;
    return missed;
}

uint8_t contact_listed(uint8_t slot) __z88dk_fastcall
{
    const ContactProfile *c = contacts_profile(slot);
    return c->id && (!favorites_only || c->favorite);
}

/* Display order: online favourites, other online rows, then offline rows; slot order within
   each. 255 starts the walk and MAX_CONTACTS ends it. */
static uint8_t group(uint8_t slot) __z88dk_fastcall
{
    const ContactProfile *c = contacts_profile(slot);
    return c->online ? !c->favorite : 2;
}
uint8_t contact_next(uint8_t slot) __z88dk_fastcall
{
    uint8_t g = 0, i = 0;
    if (slot < MAX_CONTACTS) { g = group(slot); i = slot + 1; }
    for (; g < 3; ++g, i = 0)
        for (; i < MAX_CONTACTS; ++i)
            if (contact_listed(i) && group(i) == g) return i;
    return MAX_CONTACTS;
}
uint8_t contact_prev(uint8_t slot) __z88dk_fastcall
{
    uint8_t g = 2, i = MAX_CONTACTS;
    if (slot < MAX_CONTACTS) { g = group(slot); i = slot; }
    for (;;) {
        while (i) if (contact_listed(--i) && group(i) == g) return i;
        if (!g--) return MAX_CONTACTS;
        i = MAX_CONTACTS;
    }
}

/* Borrowed until the next call. */
const char *peer_serial(uint8_t slot) __z88dk_fastcall
{
    static const char digits[] = "0123456789abcdef";
    const ContactEntry *c = entry_at(slot);
    uint8_t i;
    char *s = serial_text;
    if (!c->peer.id) return "";
    for (i = 0; i < 8; ++i) { *s++ = digits[c->serial[i] >> 4]; *s++ = digits[c->serial[i] & 15]; }
    *s = 0;
    return serial_text;
}
uint8_t peer_state(uint8_t slot) __z88dk_fastcall { return contacts_profile(slot)->state; }

uint8_t peer_presence(uint8_t slot) __z88dk_fastcall
{
    const ContactProfile *c = contacts_profile(slot);
    return (c->id ? PEER_KNOWN : 0) | (c->online ? PEER_ONLINE : 0) |
           (c->trust == TRUST_ACCEPTED ? PEER_ACCEPTED : 0);
}
