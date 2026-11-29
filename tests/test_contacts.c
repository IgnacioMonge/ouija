/* Directory-only transcript: no controller, conversation, disk or network is linked. */
#include "contacts.h"
#include "peer_directory.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    const char *serial = "0123456789abcdef";
    uint8_t changed, slot;
    contacts_init();
    assert(contacts_find(serial) == MAX_CONTACTS);
    slot = contacts_peer(serial, "Ada", 1, &changed);
    assert(slot == 0 && changed == 2 && !strcmp(peer_serial(slot), serial));
    assert(contacts_find(serial) == slot);
    assert(peer_presence(slot) == (PEER_KNOWN | PEER_ONLINE));
    assert(contacts_state(slot, 2, 1) && peer_state(slot) == 2);
    contacts_restore(slot, 1, 1);
    assert(contact_at(slot)->peer.favorite && !(peer_presence(slot) & PEER_ACCEPTED));
    contacts_block(slot, 0);
    assert(peer_presence(slot) & PEER_ACCEPTED);
    contacts_favorite(slot, 0);
    assert(!contact_at(slot)->peer.favorite && (peer_presence(slot) & PEER_ACCEPTED));
    contacts_offline();
    assert(peer_presence(slot) == (PEER_KNOWN | PEER_ACCEPTED));
    assert(!contacts_state(MAX_CONTACTS, 0, 0));
    strcpy(contact_at(slot)->chat.draft, "other owner");
    contacts_forget(slot);
    assert(contacts_find(serial) == MAX_CONTACTS);
    assert(!peer_presence(slot) && !*peer_serial(slot));
    assert(!strcmp(contact_at(slot)->chat.draft, "other owner"));
    puts("PASS: standalone directory, presence, consent and slot ownership");
    return 0;
}
