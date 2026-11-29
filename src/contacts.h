/* Contact directory, presence and local consent; GPL-2.0-only. */
#ifndef OUIJA_CONTACTS_H
#define OUIJA_CONTACTS_H
#include "contact_profile.h"

extern char self_name[13];
extern uint8_t local_state, trust[MAX_CONTACTS], favorites_only;
const ContactProfile *contacts_profile(uint8_t slot) __z88dk_fastcall;
void contacts_toggle_favorites(void);
uint8_t contact_listed(uint8_t slot) __z88dk_fastcall;
void contacts_init(void);
void contacts_offline(void);
void contacts_name(const char *name) __z88dk_fastcall;
/* A saved serial can be absent from the current directory. */
uint8_t contacts_find(const char *serial) __z88dk_fastcall;
void contacts_local_state(uint8_t state) __z88dk_fastcall;
/* Returns the slot; changed is 0 unchanged, 1 updated, 2 newly allocated. */
uint8_t contacts_peer(const char *serial, const char *name, uint8_t online, uint8_t *changed) __z88dk_callee;
uint8_t contacts_state(uint8_t slot, uint8_t state, uint8_t online) __z88dk_callee;
void contacts_restore(uint8_t slot, uint8_t favorite, uint8_t blocked) __z88dk_callee;
void contacts_consent(uint8_t slot, uint8_t consent) __z88dk_callee;
void contacts_favorite(uint8_t slot, uint8_t value) __z88dk_callee;
void contacts_block(uint8_t slot, uint8_t value) __z88dk_callee;
void contacts_saved_removed(uint8_t slot, uint8_t list) __z88dk_callee;
void contacts_forget(uint8_t slot) __z88dk_fastcall;
#endif
