/* Fixed application bindings for the resident cartridge and the offline demo. */
#include "contacts.h"
#include "peer_directory.h"
#include "roster_prefs.h"
#include "saved.h"
#include "view.h"
#include "conversation_ports.h"

#ifdef OUIJA_HOST
const ContactProfile *view_peer(uint8_t slot) __z88dk_fastcall { return &contact_at(slot)->peer; }
const ConversationState *view_chat(uint8_t slot) __z88dk_fastcall { return conversation_state(slot); }
uint8_t view_saved_ready(uint8_t list) __z88dk_fastcall { return saved_ready(list); }
const char *view_saved_entry(uint8_t list, uint8_t index) __z88dk_callee { return saved_entry(list, index); }
uint8_t peer_blocked_serial(const char *serial) __z88dk_fastcall { return saved_is_blocked(serial); }
#endif

const char *view_saved_name(const char *serial) __z88dk_fastcall
{
    uint8_t slot = contacts_find(serial);
    return slot == MAX_CONTACTS ? 0 : conversation_peer_name(slot);
}

const char *view_history(uint8_t slot, uint8_t row) __z88dk_callee
{
    return history_read((uint16_t)slot * HISTORY_ROWS + row);
}
ConversationState *conversation_state(uint8_t slot) __z88dk_fastcall { return &contact_at(slot)->chat; }
const char *conversation_peer_name(uint8_t slot) __z88dk_fastcall { return contact_at(slot)->peer.name; }

void roster_restore_slot(uint8_t slot) __z88dk_fastcall
{
    const char *serial = peer_serial(slot);
    contacts_restore(slot, saved_is_favorite(serial), saved_is_blocked(serial));
}

void roster_refresh_saved(void)
{
    uint8_t i;
    for (i = 0; i < MAX_CONTACTS; ++i)
        if (contact_at(i)->peer.id) roster_restore_slot(i);
}

uint8_t roster_save_favorite(uint8_t slot, uint8_t on) __z88dk_callee
{
    if (!saved_set_favorite(peer_serial(slot), on)) return 0;
    contacts_favorite(slot, on);
    return 1;
}

uint8_t roster_save_block(uint8_t slot, uint8_t on) __z88dk_callee
{
    if (!saved_set_blocked(peer_serial(slot), on)) return 0;
    contacts_block(slot, on);
    return 1;
}
