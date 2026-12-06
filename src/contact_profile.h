/* Directory facts shared with read-only presentation adapters. */
#ifndef OUIJA_CONTACT_PROFILE_H
#define OUIJA_CONTACT_PROFILE_H
#include "client_limits.h"
#define LOBBY_ROWS 12
#define VIEW_LOBBY 255
#define LOBBY_GROUPS 5u
#define LOBBY_CONNECTED MAX_CONTACTS
#define LOBBY_FAVORITES (MAX_CONTACTS + 1u)
#define LOBBY_PUBLIC (MAX_CONTACTS + 2u)
#define LOBBY_BLOCKED (MAX_CONTACTS + 3u)
/* Listed first, above CONNECTED; the code comes last so the older headings keep theirs. */
#define LOBBY_REQUESTS (MAX_CONTACTS + 4u)

#define TRUST_NONE 0
#define TRUST_REQUEST 1
#define TRUST_ACCEPTED 2
/* Listed and selectable, never paired: its chat stays closed until USERS > UNBLCK. */
#define TRUST_BLOCKED 3

typedef struct {
    uint16_t id;
    char name[13];
    uint8_t online, state, favorite, trust;
} ContactProfile;
#endif
