/* Copyright (C) 2026 M. Ignacio Monge Garcia; GPL-2.0-only. */
#include "contacts.h"
#include "peer_directory.h"
#include <stddef.h>
#include <string.h>

typedef struct {
    ContactProfile peer;
    char serial[17];
} ContactEntry;

OUIJA_STATIC_ASSERT(peer_at_zero, offsetof(ContactEntry, peer) == 0);
#ifndef OUIJA_HOST
OUIJA_STATIC_ASSERT(contact_entry_size, sizeof(ContactEntry) == 36u);
#endif

static ContactEntry contacts[MAX_CONTACTS];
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
    memset(contacts, 0, sizeof contacts);
    local_state = favorites_only = 0;
}

void contacts_offline(void)
{
    uint8_t i;
    for (i = 0; i < MAX_CONTACTS; ++i) entry_at(i)->peer.online = 0;
}

static uint8_t find_slot(const char *serial, uint8_t allow_new) __z88dk_callee
{
    uint8_t i, empty = MAX_CONTACTS;
    const ContactEntry *c = contacts;
    for (i = 0; i < MAX_CONTACTS; ++i, ++c) {
        if (c->peer.id) {
            if (!strcmp(c->serial, serial)) return i;
        } else if (empty == MAX_CONTACTS) empty = i;
    }
    return allow_new ? empty : MAX_CONTACTS;
}
uint8_t contacts_find(const char *serial) __z88dk_fastcall { return find_slot(serial, 0); }

uint8_t contacts_peer(const char *serial, const char *name, uint8_t online, uint8_t *changed) __z88dk_callee
{
    uint8_t slot;
    ContactEntry *c;
    char clean[13];
    *changed = CONTACT_UNCHANGED;
    /* match_api accepts only 16 lowercase hex digits; this guards ContactEntry.serial. */
    if (!serial || online > 1 || strlen(serial) != 16) return MAX_CONTACTS;
    slot = find_slot(serial, 1);
    if (slot == MAX_CONTACTS) return slot;
    c = entry_at(slot);
    name = name && *name ? name : serial;
    strncpy(clean, name, 12);
    clean[12] = 0;
    if (!c->peer.id) {
        *changed = CONTACT_ADDED;
        c->peer.id = slot + 1;
        strcpy(c->serial, serial);
    } else if (strcmp(c->peer.name, clean)) {
        *changed = CONTACT_RENAMED;
    } else {
        if (c->peer.online == online) return slot;
        *changed = CONTACT_PRESENCE_CHANGED;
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
}

uint8_t contact_listed(uint8_t slot) __z88dk_fastcall
{
    const ContactProfile *c = contacts_profile(slot);
    return c->id && (!favorites_only || c->favorite);
}

const char *peer_serial(uint8_t slot) __z88dk_fastcall { return entry_at(slot)->serial; }
uint8_t peer_state(uint8_t slot) __z88dk_fastcall { return contacts_profile(slot)->state; }

uint8_t peer_presence(uint8_t slot) __z88dk_fastcall
{
    const ContactProfile *c = contacts_profile(slot);
    return (c->id ? PEER_KNOWN : 0) | (c->online ? PEER_ONLINE : 0) |
           (c->trust == TRUST_ACCEPTED ? PEER_ACCEPTED : 0);
}
