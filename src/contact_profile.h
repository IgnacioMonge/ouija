/* Directory facts shared with read-only presentation adapters. */
#ifndef OUIJA_CONTACT_PROFILE_H
#define OUIJA_CONTACT_PROFILE_H
#include "client_limits.h"
#define LOBBY_ROWS 12
#define VIEW_LOBBY 255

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
