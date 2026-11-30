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
    assert(contacts_profile(slot)->favorite && !(peer_presence(slot) & PEER_ACCEPTED));
    contacts_block(slot, 0);
    assert(peer_presence(slot) & PEER_ACCEPTED);
    contacts_favorite(slot, 0);
    assert(!contacts_profile(slot)->favorite && (peer_presence(slot) & PEER_ACCEPTED));
    contacts_offline();
    assert(peer_presence(slot) == (PEER_KNOWN | PEER_ACCEPTED));
    assert(!contacts_state(MAX_CONTACTS, 0, 0));
    contacts_forget(slot);
    assert(contacts_find(serial) == MAX_CONTACTS);
    assert(!peer_presence(slot) && !*peer_serial(slot));
    /* The full directory, binary serials, rejected text and the per-reply seen bits. */
    {
        char id[17];
        unsigned i;
        contacts_init();
        for (i = 0; i < MAX_CONTACTS; ++i) {
            snprintf(id, sizeof id, "%016x", i * 0x1111u + 0xa0u);
            assert(contacts_peer(id, "P", 1, &changed) == i && changed == 2 && !strcmp(peer_serial(i), id));
        }
        assert(contacts_peer("ffffffffffffffff", "Full", 1, &changed) == MAX_CONTACTS && !changed);
        assert(contacts_find("00000000000000A0") == MAX_CONTACTS && contacts_find("00000000000000a") == MAX_CONTACTS);
        assert(contacts_find("00000000000000a0") == 0 && contacts_find("00000000000000a0x") == MAX_CONTACTS);
        assert(contacts_peer("00000000000000A0", "Upper", 1, &changed) == MAX_CONTACTS);
        for (i = 0; i < MAX_CONTACTS; ++i) assert(!contacts_missed(i));      /* all listed */
        for (i = 0; i < MAX_CONTACTS; ++i) assert(contacts_missed(i));       /* none since */
        assert(contacts_peer("00000000000000a0", "P", 1, &changed) == 0 && !changed);
        assert(!contacts_missed(0) && contacts_missed(0) && contacts_missed(1));
        assert(contacts_peer(peer_serial(5), "P", 1, &changed) == 5);
        contacts_forget(5); assert(contacts_missed(5));                      /* forgetting clears */
    }
    puts("PASS: standalone directory, 64 binary serials, lobby sweep bits, presence, consent and slot ownership");
    return 0;
}
