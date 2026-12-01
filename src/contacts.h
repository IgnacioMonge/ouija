/* Contact directory, presence and local consent; GPL-2.0-only. */
#ifndef OUIJA_CONTACTS_H
#define OUIJA_CONTACTS_H
#include "contact_profile.h"

/* Read-only profile, borrowed until a call reads another slot: the name is in cartridge SRAM.
   Changes to the same slot show through it. Contactos alone changes it through the calls below. */
const ContactProfile *contacts_profile(uint8_t slot) __z88dk_fastcall;
/* The same facts without the name (no SRAM read); borrowed like contacts_profile. */
const ContactProfile *contacts_status(uint8_t slot) __z88dk_fastcall;
/* Changes whenever any row's name may have changed. */
uint8_t contacts_names(void);
/* The slot's packed facts: equal bytes draw the same row, given the same name. 0 if unknown. */
uint8_t contacts_bits(uint8_t slot) __z88dk_fastcall;
uint8_t contacts_count(void);   /* known rows, listed or not */
uint8_t contact_listed(uint8_t slot) __z88dk_fastcall;
/* Listed rows in display order: online favourites, other online, offline. 255 starts the walk;
   MAX_CONTACTS when none is left. */
/* The display order by rank: listed rows, a row's rank (255 if not listed), the row at a rank
   (MAX_CONTACTS past the end). */
uint8_t contact_total(void);
/* Changes whenever the display order is rebuilt. */
uint8_t contact_order(void);
uint8_t contact_rank(uint8_t slot) __z88dk_fastcall;
uint8_t contact_at(uint8_t rank) __z88dk_fastcall;
uint8_t contact_next(uint8_t slot) __z88dk_fastcall;
uint8_t contact_prev(uint8_t slot) __z88dk_fastcall;
/* USERS > FAVS: the lobby lists only favourites while set. */
uint8_t contacts_filtered(void);
void contacts_toggle_favorites(void);
uint8_t contacts_local(void);
void contacts_local_state(uint8_t state) __z88dk_fastcall;
void contacts_init(void);
void contacts_offline(void);
/* A saved serial can be absent from the current directory. */
uint8_t contacts_find(const char *serial) __z88dk_fastcall;
enum { CONTACT_UNCHANGED, CONTACT_PRESENCE_CHANGED, CONTACT_ADDED, CONTACT_RENAMED };
/* Returns the slot and reports which part of the directory changed. */
uint8_t contacts_peer(const char *serial, const char *name, uint8_t online, uint8_t *changed) __z88dk_callee;
uint8_t contacts_state(uint8_t slot, uint8_t state, uint8_t online) __z88dk_callee;
/* Consent. A request rings only a contact that is neither accepted nor blocked: its row
   asks until it is answered or expires. A link accepts a contact that had not asked. */
void contacts_request(uint8_t slot) __z88dk_fastcall;
uint8_t contacts_asking(uint8_t slot) __z88dk_fastcall;
uint8_t contacts_expire(uint8_t slot) __z88dk_fastcall;   /* 1 when a ringing request ended */
uint8_t contacts_linked(uint8_t slot) __z88dk_fastcall;   /* 1 when the link accepted it */
void contacts_answer(uint8_t slot, uint8_t accept) __z88dk_callee;
/* Persisted preferences, applied after Persistencia stored them. */
void contacts_restore(uint8_t slot, uint8_t favorite, uint8_t blocked) __z88dk_callee;
void contacts_favorite(uint8_t slot, uint8_t value) __z88dk_callee;
void contacts_block(uint8_t slot, uint8_t value) __z88dk_callee;
void contacts_saved_removed(uint8_t slot, uint8_t list) __z88dk_callee;
void contacts_forget(uint8_t slot) __z88dk_fastcall;
/* 1 when the lobby reply that just ended left the slot out; each call starts the next one. */
/* The next known slot from slot on that the reply under way left out (clearing its bit), or
   MAX_CONTACTS: the sweep at the end of a reply visits only those. */
uint8_t contacts_next_missed(uint8_t slot) __z88dk_fastcall;
uint8_t contacts_missed(uint8_t slot) __z88dk_fastcall;
#endif
