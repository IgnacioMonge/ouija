/* Fixed application bindings for the resident cartridge and the offline demo. */
#include "contacts.h"
#include "conversation.h"
#include "peer_directory.h"
#include "roster_prefs.h"
#include "saved.h"
#include "view.h"
#include "conversation_ports.h"

#include "history.h"
#include "memory.h"
#include "net.h"
#include "sound.h"

const char *view_peer_label(uint8_t slot) __z88dk_fastcall { return contacts_label(slot, net_name()); }

void view_frame(void) { memory_unpack(MEMORY_FRAME_AT, (void *)0x4000); }
void view_menu(uint8_t *attrs) __z88dk_fastcall
{
    uint8_t row;
    for (row = 0; row < 4; ++row)
        memory_read(MEMORY_ASSETS, MEMORY_MENU_AT + row * 30u, (void *)(uintptr_t)(0x52E1u + ((uint16_t)row << 8)), 30);
    if (attrs) memory_read(MEMORY_ASSETS, MEMORY_MENU_AT + 120u, attrs, 32);
}
void view_theme(uint8_t theme) __z88dk_fastcall
{
    memory_unpack(MEMORY_THEMES_AT + (uint16_t)(theme - 1u) * MEMORY_THEME_SLOT, (void *)0x5800);
}

#ifdef OUIJA_HOST
/* The cartridge binds these identical ABIs directly in resident_ports.asm. */
const ContactProfile *view_peer(uint8_t slot) __z88dk_fastcall { return contacts_profile(slot); }
const ContactProfile *view_status(uint8_t slot) __z88dk_fastcall { return contacts_status(slot); }
uint8_t view_names(void) { return contacts_names(); }
uint8_t view_bits(uint8_t slot) __z88dk_fastcall { return contacts_bits(slot); }
uint8_t view_asking(uint8_t slot) __z88dk_fastcall { return contacts_asking(slot); }
uint8_t view_next(uint8_t slot) __z88dk_fastcall { return contact_next(slot); }
uint8_t view_listed(void) { return contact_total(); }
uint8_t view_order(void) { return contact_order(); }
uint8_t view_rank(uint8_t slot) __z88dk_fastcall { return contact_rank(slot); }
uint8_t view_at(uint8_t rank) __z88dk_fastcall { return contact_at(rank); }
uint8_t view_count(void) { return contacts_online(); }
const char *view_draft(uint8_t slot) __z88dk_fastcall { return conversation_draft(slot); }
const char *view_text(const char *text) __z88dk_fastcall { return memory_text(text); }
uint8_t view_local_state(void) { return contacts_local(); }
uint8_t peer_local_state(void) { return contacts_local(); }
uint8_t peer_blocked(const char *serial) __z88dk_fastcall { return saved_is_blocked(serial); }
const ConversationState *view_chat(uint8_t slot) __z88dk_fastcall { return conversation_state(slot); }
const char *view_history(uint8_t slot, uint8_t row) __z88dk_callee { return conversation_line(slot, row); }
uint8_t view_saved_ready(uint8_t list) __z88dk_fastcall { return saved_ready(list); }
const char *view_saved_entry(uint8_t list, uint8_t index) __z88dk_callee { return saved_entry(list, index); }
uint8_t view_sound_mask(void) { return sound_mask(); }
const char *view_service(void) { return net_service(); }
const char *view_name(void) { return net_name(); }
const char *conversation_history_read(uint16_t key) __z88dk_fastcall { return history_read(key); }
uint8_t conversation_history_write(uint16_t key, const char *text) __z88dk_callee { return history_write(key, text); }
#endif

const char *view_saved_name(const char *serial) __z88dk_fastcall
{
    uint8_t slot = contacts_find(serial);
    return slot == MAX_CONTACTS ? saved_cached_friend(serial) : conversation_peer_name(slot);
}

const char *conversation_peer_name(uint8_t slot) __z88dk_fastcall { return contacts_profile(slot)->name; }

void roster_restore_slot(uint8_t slot) __z88dk_fastcall
{
    const char *serial = peer_serial(slot);
    contacts_restore(slot, saved_is_favorite(serial), saved_is_blocked(serial));
}

void roster_refresh_saved(void)
{
    uint8_t i;
    for (i = 0; i < MAX_CONTACTS; ++i)
        if (peer_presence(i) & PEER_KNOWN) roster_restore_slot(i);
}

OUIJA_STATIC_ASSERT(roster_unverified, ROSTER_UNVERIFIED == SAVED_LIST_UNVERIFIED);
uint8_t roster_remember_friend(uint8_t slot) __z88dk_fastcall
{
    return saved_store_friend(peer_serial(slot), contacts_profile(slot)->name);
}

uint8_t roster_save_favorite(uint8_t slot, uint8_t on) __z88dk_callee
{
    uint8_t r = saved_set_favorite(peer_serial(slot), on);
    if (r != 1) return r;
    contacts_favorite(slot, on);
    return 1;
}

uint8_t roster_save_block(uint8_t slot, uint8_t on) __z88dk_callee
{
    uint8_t r = saved_set_blocked(peer_serial(slot), on);
    if (r != 1) return r;
    contacts_block(slot, on);
    return 1;
}

uint8_t roster_remove_saved(uint8_t list, uint8_t index) __z88dk_callee
{
    uint8_t l = list - 1, slot, r;
    const char *id = saved_entry(l, index);
    if (!id) return 0;
    slot = contacts_find(id);
    r = saved_remove(l, index);
    if (r != 1) return r == SAVED_LIST_UNVERIFIED ? ROSTER_UNVERIFIED : 1;
    if (slot == MAX_CONTACTS) return 3;
    contacts_saved_removed(slot, list);
    return 4;
}
