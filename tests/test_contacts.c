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
        peer_list_begin(); /* The first response stopped after slot 5. The retry lists only slot 6. */
        assert(contacts_peer(peer_serial(6), "P", 1, &changed) == 6);
        assert(contacts_missed(5) && !contacts_missed(6));
        assert(contacts_peer(peer_serial(5), "P", 1, &changed) == 5);
        contacts_forget(5); assert(contacts_missed(5));                      /* forgetting clears */
    }
    /* Display order: online favourites, other online rows, offline rows; slot order in each. */
    {
        static const uint8_t order[] = {3, 5, 6, 0, 2, 4, 1};
        char id[17];
        unsigned i;
        uint8_t at;
        contacts_init();
        for (i = 0; i < 7; ++i) {
            snprintf(id, sizeof id, "%016x", i + 1);
            assert(contacts_peer(id, "P", i != 1 && i != 6, &changed) == i);
        }
        contacts_favorite(3, 1); contacts_favorite(5, 1); contacts_favorite(6, 1); /* 6 is offline */
        for (at = 255, i = 0; i < 7; ++i) assert((at = contact_next(at)) == order[i]);
        assert(contact_next(at) == MAX_CONTACTS);
        for (at = 255, i = 7; i--;) assert((at = contact_prev(at)) == order[i]);
        assert(contact_prev(at) == MAX_CONTACTS);
        contacts_toggle_favorites(); /* FAVS: only favourites, still online first */
        assert(contact_next(255) == 3 && contact_next(3) == 5 && contact_next(5) == 6 && contact_next(6) == MAX_CONTACTS);
        assert(contact_prev(255) == 6 && contact_prev(3) == MAX_CONTACTS);
        contacts_toggle_favorites();
        assert(contacts_state(3, 0, 0) && contact_next(255) == 5 && contact_prev(255) == 1 && contact_prev(6) == 3);
    }
    /* Headings are display rows only; links are confirmed, idempotent and clear on loss. */
    {
        char id[17]; unsigned i;
        static const uint8_t visual[] = {LOBBY_CONNECTED, 2, LOBBY_FAVORITES, 0, 3,
                                        LOBBY_PUBLIC, 1, LOBBY_BLOCKED, 4};
        contacts_init();
        for (i = 0; i < 5; ++i) {
            snprintf(id, sizeof id, "%016x", i + 1);
            assert(contacts_peer(id, "P", i != 3, &changed) == i);
        }
        contacts_favorite(0, 1); contacts_favorite(3, 1); contacts_favorite(4, 1);
        assert(contacts_set_linked(2, 1) && !contacts_set_linked(2, 1));
        contacts_block(4, 1);
        assert(!contacts_set_linked(4, 1) && !contacts_set_linked(3, 1));
        assert(contact_total() == sizeof visual);
        for (i = 0; i < sizeof visual; ++i) {
            assert(contact_at(i) == visual[i]);
            if (visual[i] < MAX_CONTACTS) assert(contact_rank(visual[i]) == i);
        }
        assert(contact_at(sizeof visual) == VIEW_LOBBY);
        assert(contact_next(255) == 2 && contact_prev(2) == MAX_CONTACTS);
        assert(contact_next(2) == 0 && contact_prev(0) == 2);
        assert(contact_next(1) == 4 && contact_next(4) == MAX_CONTACTS);
        contacts_toggle_favorites();
        assert(contact_total() == 5 && contact_next(255) == 0 && contact_prev(255) == 4);
        contacts_toggle_favorites();
        assert(contacts_state(2, 0, 0));
        assert(!contacts_set_linked(2, 0) && contact_at(0) == LOBBY_FAVORITES);
        contacts_state(2, 0, 1); assert(contacts_set_linked(2, 1));
        contacts_offline(); assert(!contacts_set_linked(2, 0));
        contacts_state(2, 0, 1); assert(contacts_set_linked(2, 1));
        contacts_block(2, 1); assert(!contacts_set_linked(2, 0));
        contacts_forget(2); assert(!contacts_set_linked(2, 1));
    }
    puts("PASS: standalone directory, display order, 128 binary serials and nonselectable lobby headings, lobby sweep bits, presence, consent and slot ownership");
    return 0;
}
