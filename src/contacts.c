/* Copyright (C) 2026 M. Ignacio Monge Garcia; GPL-2.0-only. */
#include "contacts.h"
#include "saved.h"
#include <string.h>

Contact contacts[MAX_CONTACTS];
/* One call per site: SDCC otherwise expands the 161-byte index multiply at each of them. */
Contact *contact_at(uint8_t slot) __z88dk_fastcall { return contacts + slot; }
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
    memset(contacts, 0, sizeof contacts);
    memset(trust, 0, sizeof trust);
    contacts_name(0);
    local_state = favorites_only = 0;
}

void contacts_offline(void)
{
    uint8_t i;
    for (i = 0; i < MAX_CONTACTS; ++i) contact_at(i)->online = 0;
}

uint8_t contacts_peer(const char *serial, const char *name, uint8_t online, uint8_t *changed) __z88dk_callee
{
    uint8_t i, slot = MAX_CONTACTS;
    Contact *c;
    *changed = 0;
    /* match_api accepts only 16 lowercase hex digits; this guards Contact.serial. */
    if (!serial || online > 1 || strlen(serial) != 16) return MAX_CONTACTS;
    for (i = 0; i < MAX_CONTACTS; ++i) {
        if (!contact_at(i)->id) { if (slot == MAX_CONTACTS) slot = i; }
        else if (!strcmp(contact_at(i)->serial, serial)) { slot = i; break; }
    }
    if (slot == MAX_CONTACTS) return slot;
    c = contact_at(slot);
    name = name && *name ? name : serial;
    if (!c->id) {
        *changed = 2;
        c->id = slot + 1;
        strcpy(c->serial, serial);
        c->favorite = saved_is_favorite(serial) != 0;
        trust[slot] = saved_is_blocked(serial) ? TRUST_BLOCKED : c->favorite ? TRUST_ACCEPTED : TRUST_NONE;
    } else if (!strncmp(c->name, name, 12) && c->online == online) return slot;
    strncpy(c->name, name, 12);
    c->name[12] = 0;
    c->online = online;
    if (!*changed) *changed = 1;
    return slot;
}

uint8_t contacts_state(uint8_t slot, uint8_t state, uint8_t online) __z88dk_callee
{
    Contact *c = contact_at(slot);
    if (slot >= MAX_CONTACTS || !c->id || state > 2 || online > 1) return 0;
    if (c->state == state && c->online == online) return 0;
    c->state = state;
    c->online = online;
    return 1;
}

void contacts_consent(uint8_t slot, uint8_t consent) __z88dk_callee { trust[slot] = consent; }

uint8_t contacts_blocked_serial(const char *serial) __z88dk_fastcall { return saved_is_blocked(serial); }

void contacts_refresh_saved(void)
{
    uint8_t i;
    Contact *c;
    for (i = 0; i < MAX_CONTACTS; ++i) {
        c = contact_at(i);
        if (!c->id) continue;
        c->favorite = saved_is_favorite(c->serial);
        if (saved_is_blocked(c->serial)) trust[i] = TRUST_BLOCKED;
        else if (trust[i] == TRUST_BLOCKED) trust[i] = c->favorite ? TRUST_ACCEPTED : TRUST_NONE;
        else if (c->favorite) trust[i] = TRUST_ACCEPTED;
    }
}

uint8_t contacts_favorite(uint8_t slot, uint8_t value) __z88dk_callee
{
    Contact *c = contact_at(slot);
    if (!saved_set_favorite(c->serial, value)) return 0;
    c->favorite = value;
    if (value && trust[slot] != TRUST_BLOCKED) trust[slot] = TRUST_ACCEPTED;
    return 1;
}

uint8_t contacts_block(uint8_t slot, uint8_t value) __z88dk_callee
{
    Contact *c = contact_at(slot);
    if (!saved_set_blocked(c->serial, value)) return 0;
    trust[slot] = value ? TRUST_BLOCKED : c->favorite ? TRUST_ACCEPTED : TRUST_NONE;
    return 1;
}

void contacts_saved_removed(uint8_t slot, uint8_t list) __z88dk_callee
{
    Contact *c = contact_at(slot);
    if (list == 1) c->favorite = 0;
    else trust[slot] = c->favorite ? TRUST_ACCEPTED : TRUST_NONE;
}

void contacts_forget(uint8_t slot) __z88dk_fastcall
{
    memset(contact_at(slot), 0, sizeof(Contact));
    trust[slot] = 0;
}

uint8_t contact_listed(uint8_t slot) __z88dk_fastcall
{
    Contact *c = contact_at(slot);
    return c->id && (!favorites_only || c->favorite);
}
