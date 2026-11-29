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
OUIJA_STATIC_ASSERT(contact_entry_size, sizeof(ContactEntry) == 35u);
#endif

ContactEntry contacts[MAX_CONTACTS];
/* One call per site: SDCC otherwise expands the 35-byte index multiply at each of them. */
static ContactEntry *entry_at(uint8_t slot) __z88dk_fastcall { return contacts + slot; }
const ContactProfile *contacts_profile(uint8_t slot) __z88dk_fastcall { return &entry_at(slot)->peer; }
void contacts_toggle_favorites(void) { favorites_only ^= 1; }
char self_name[13];
uint8_t local_state, trust[MAX_CONTACTS], favorites_only;
static const char default_name[] = "Spectranext";

void contacts_name(const char *name) __z88dk_fastcall
{
    strncpy(self_name, name && *name ? name : default_name, 12);
    self_name[12] = 0;
}

void contacts_local_state(uint8_t state) __z88dk_fastcall { local_state = state; }

void contacts_init(void)
{
    uint8_t i;
    for (i = 0; i < MAX_CONTACTS; ++i) contacts_forget(i);
    contacts_name(0);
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
    *changed = 0;
    /* match_api accepts only 16 lowercase hex digits; this guards ContactEntry.serial. */
    if (!serial || online > 1 || strlen(serial) != 16) return MAX_CONTACTS;
    slot = find_slot(serial, 1);
    if (slot == MAX_CONTACTS) return slot;
    c = entry_at(slot);
    name = name && *name ? name : serial;
    strncpy(clean, name, 12);
    clean[12] = 0;
    if (!c->peer.id) {
        *changed = 2;
        c->peer.id = slot + 1;
        strcpy(c->serial, serial);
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

void contacts_consent(uint8_t slot, uint8_t consent) __z88dk_callee { trust[slot] = consent; }

void contacts_restore(uint8_t slot, uint8_t favorite, uint8_t blocked) __z88dk_callee
{
    entry_at(slot)->peer.favorite = favorite;
    if (blocked) trust[slot] = TRUST_BLOCKED;
    else if (trust[slot] == TRUST_BLOCKED || favorite) trust[slot] = favorite ? TRUST_ACCEPTED : TRUST_NONE;
}

void contacts_favorite(uint8_t slot, uint8_t value) __z88dk_callee
{
    entry_at(slot)->peer.favorite = value;
    if (value && trust[slot] != TRUST_BLOCKED) trust[slot] = TRUST_ACCEPTED;
}

void contacts_block(uint8_t slot, uint8_t value) __z88dk_callee
{
    trust[slot] = value ? TRUST_BLOCKED : entry_at(slot)->peer.favorite ? TRUST_ACCEPTED : TRUST_NONE;
}

void contacts_saved_removed(uint8_t slot, uint8_t list) __z88dk_callee
{
    ContactEntry *c = entry_at(slot);
    if (list == 1) c->peer.favorite = 0;
    else trust[slot] = c->peer.favorite ? TRUST_ACCEPTED : TRUST_NONE;
}

void contacts_forget(uint8_t slot) __z88dk_fastcall
{
    memset(entry_at(slot), 0, sizeof(ContactEntry));
    trust[slot] = 0;
}

uint8_t contact_listed(uint8_t slot) __z88dk_fastcall
{
    const ContactProfile *c = contacts_profile(slot);
    return c->id && (!favorites_only || c->favorite);
}

const char *peer_serial(uint8_t slot) __z88dk_fastcall { return entry_at(slot)->serial; }
uint8_t peer_local_state(void) { return local_state; }
uint8_t peer_state(uint8_t slot) __z88dk_fastcall { return contacts_profile(slot)->state; }

uint8_t peer_presence(uint8_t slot) __z88dk_fastcall
{
    const ContactProfile *c = contacts_profile(slot);
    return (c->id ? PEER_KNOWN : 0) | (c->online ? PEER_ONLINE : 0) |
           (trust[slot] == TRUST_ACCEPTED ? PEER_ACCEPTED : 0);
}
